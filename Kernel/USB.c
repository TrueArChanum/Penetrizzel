
// USB.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "USB.h"
#include "PCI.h"
#include "USB_MSC.h"
#include "kprintf.h"
#include "xHCI.h"
#include <string.h>

typedef enum
{
    USB_DEVICE_TYPE_UNKNOWN = 0,
    USB_DEVICE_TYPE_HID,
    USB_DEVICE_TYPE_MASS_STORAGE,
    USB_DEVICE_TYPE_HUB,
    USB_DEVICE_TYPE_OTHER
} USB_DEVICE_TYPE;


static USB_DEVICE usb_devices[USB_MAX_DEVICES];
static uint32_t usb_device_count;
static uint32_t usb_xhci_controller_count;

static const PCI_DEVICE *usb_xhci_pci_devices[USB_MAX_XHCI_CONTROLLERS];
static bool usb_xhci_initialized[USB_MAX_XHCI_CONTROLLERS];


//BEGIN USB_MSC
#define USB_MSC_DMA_BUFFER_SIZE (32u * 4096u)   // reusable 128 KiB DMA buffer per xHCI controller
// BUG? USB MSC layer currently has a 128 KiB DMA buffer, while the xHCI bulk-transfer implementation limits an individual transfer to 64 KiB.

static DMA_BUFFER usb_msc_dma_buffers[USB_MAX_XHCI_CONTROLLERS];
static bool usb_msc_dma_ready[USB_MAX_XHCI_CONTROLLERS];
static bool usb_msc_dma_busy[USB_MAX_XHCI_CONTROLLERS];

//NOTE: The transport callback bridges the two interfaces without losing the actual byte count or masking xHCI errors.
//#define USB_MSC_TRANSFER_TIMEOUT_MS 1000u // BUG FAS FORMAT might fail!
// #define USB_MSC_TRANSFER_TIMEOUT_MS 5000u   // NOTE works! TODO finetune!
#define USB_MSC_TRANSFER_TIMEOUT_MS 2500u   // ⚠️ TEST, seems to work...

typedef struct
{
    uint32_t controller_index;
    uint8_t slot_id;
} USB_MSC_Transport;

typedef enum
{
    USB_MSC_RECORD_FREE = 0,
    USB_MSC_RECORD_RESERVED,
    USB_MSC_RECORD_INITIALIZED,
    USB_MSC_RECORD_REGISTERED
} USB_MSC_RecordState;

typedef struct
{
    USB_MSC_RecordState state;

    bool occupied;
    USB_DEVICE device;
    USB_MSC_Transport transport;
    USB_MSC msc;
    uint32_t fas_device_id;

    uint8_t root_port_id;
    uint8_t hub_slot_id;
    uint8_t hub_port_id;
} USB_MSC_Record;

static USB_MSC_Record usb_msc_records[USB_MAX_DEVICES];


typedef struct
{
    uint8_t configuration_value;

    uint8_t interface_number;
    uint8_t alternate_setting;

    uint8_t interface_class;
    uint8_t interface_subclass;
    uint8_t interface_protocol;

    uint8_t bulk_in_endpoint;
    uint16_t bulk_in_max_packet;

    uint8_t bulk_out_endpoint;
    uint16_t bulk_out_max_packet;
} USB_MSC_Interface;

static USB_MSC_Record *usb_msc_reserve_record(void)
{
    uint32_t i;

    for (i = 0; i < USB_MAX_DEVICES; ++i)
    {
        USB_MSC_Record *record = &usb_msc_records[i];

        if (record->state != USB_MSC_RECORD_FREE)
            continue;

        memset(record, 0, sizeof(*record));

        record->fas_device_id = FAS_DEVICE_ID_INVALID;
        record->state = USB_MSC_RECORD_RESERVED;
        record->occupied = true;

        return record;
    }

    return NULL;
}

static bool usb_msc_xhci_bulk_transfer(
    void *context,
    uint8_t endpoint_address,
    void *buffer,
    uint32_t length,
    uint32_t *actual_length
)
{
    USB_MSC_Transport *transport;
    DMA_BUFFER *dma;
    uint32_t controller;
    uint32_t transferred;
    bool result;

    if (actual_length == NULL)
        return false;

    *actual_length = 0u;

    if (context == NULL ||
        buffer == NULL ||
        length == 0u ||
        (endpoint_address & 0x0Fu) == 0u)
        return false;

    transport = (USB_MSC_Transport *)context;
    controller = transport->controller_index;

    if (transport->slot_id == 0u ||
        controller >= USB_MAX_XHCI_CONTROLLERS ||
        !usb_xhci_initialized[controller])
        return false;

    if (length > USB_MSC_DMA_BUFFER_SIZE ||
        usb_msc_dma_busy[controller])
        return false;

    if (!usb_msc_dma_ready[controller])
    {
        if (!dma_alloc(
                USB_MSC_DMA_BUFFER_SIZE,
                64u,
                &usb_msc_dma_buffers[controller]))
            return false;

        if (usb_msc_dma_buffers[controller].address == NULL ||
            usb_msc_dma_buffers[controller].physical == 0u ||
            usb_msc_dma_buffers[controller].size <
                USB_MSC_DMA_BUFFER_SIZE)
            return false;

        usb_msc_dma_ready[controller] = true;
    }

    dma = &usb_msc_dma_buffers[controller];
    usb_msc_dma_busy[controller] = true;

    if ((endpoint_address & 0x80u) == 0u)
        memcpy(dma->address, buffer, length);

    transferred = 0u;

    result = xhci_bulk_transfer(
        controller,
        transport->slot_id,
        endpoint_address,
        dma->address,
        length,
        &transferred,
        USB_MSC_TRANSFER_TIMEOUT_MS);

    *actual_length = transferred;

    if (transferred > length)
        result = false;

    if (result && (endpoint_address & 0x80u) != 0u)
        memcpy(buffer, dma->address, transferred);

    usb_msc_dma_busy[controller] = false;

    return result;
}

static bool usb_initialize_msc_device(
    uint32_t controller_index,
    uint8_t slot_id,
    uint8_t root_port_id,
    uint8_t hub_slot_id,
    uint8_t hub_port_id
)
{
    XHCI_DEVICE *xhci_device;
    USB_MSC_Record *record;
    USB_MSC_Interface iface;

    FAS_Status fas_status;
    USB_MSC_Status msc_status;

    uint8_t *configuration;
    uint16_t configuration_length;
    uint16_t descriptor_total_length;

    uint32_t offset;
    uint32_t descriptor_length;
    uint32_t descriptor_type;
    uint32_t endpoint_attributes;
    uint32_t endpoint_max_packet;

    uint64_t status_trb_address;

    uint32_t previous_controller;

    bool interface_active;
    bool have_bulk_in;
    bool have_bulk_out;
    bool interface_found;
    bool endpoint_in_configured;
    bool endpoint_out_configured;
    bool preserve_record;

    USB_MSC_Interface candidate;

    previous_controller = xhci_get_active_controller();

    xhci_device = NULL;
    record = NULL;

    interface_active = false;
    have_bulk_in = false;
    have_bulk_out = false;
    interface_found = false;

    endpoint_in_configured = false;
    endpoint_out_configured = false;
    preserve_record = false;

    status_trb_address = 0;

    if (slot_id == 0 || controller_index >= USB_MAX_XHCI_CONTROLLERS)
    {
        kprintf("[_msc_dev DONE 0 !]\n");
        goto done;
    }

    if (!usb_xhci_initialized[controller_index])
    {
        kprintf("[_msc_dev DONE 1 !]\n");
        goto done;
    }

    if (!xhci_select_controller(controller_index))
    {
        kprintf("[_msc_dev DONE 2 !]\n");
        goto done;
    }

    xhci_device = xhci_get_device(slot_id);

    if (xhci_device == NULL ||
        !xhci_device->allocated ||
        !xhci_device->addressed ||
        xhci_device->slot_id != slot_id)
    {
        kprintf("[_msc_dev DONE 3 !]\n");
        goto done;
    }

    record = usb_msc_reserve_record();

    if (record == NULL)
    {
        kprintf("[_msc_dev DONE 4 !]\n");
        goto done;
    }

    record->transport.controller_index = controller_index;
    record->transport.slot_id = slot_id;

    record->root_port_id = root_port_id;
    record->hub_slot_id = hub_slot_id;
    record->hub_port_id = hub_port_id;


    if (xhci_device->descriptor_buffer.address == NULL ||
        xhci_device->descriptor_buffer.physical == 0 ||
        xhci_device->descriptor_buffer.size < 9u ||
        xhci_device->descriptor_buffer.size > UINT16_MAX)
    {
        kprintf("[_msc_dev FAIL 0 !]\n");
        goto fail;
    }

    configuration =
        (uint8_t *)xhci_device->descriptor_buffer.address;

    configuration_length =
        (uint16_t)xhci_device->descriptor_buffer.size;


    if (!xhci_get_configuration_descriptor(
            slot_id,
            0,
            configuration,
            configuration_length))
    {
        kprintf("[_msc_dev FAIL 1 !]\n");
        goto fail;
    }

    if (configuration[0] < 9u ||
        configuration[1] != 0x02u)
    {
        kprintf("[_msc_dev FAIL 2 !]\n");
        goto fail;
    }

    descriptor_total_length = xhci_usb_le16(configuration + 2u);

    if (descriptor_total_length < 9u || (uint32_t)descriptor_total_length > xhci_device->descriptor_buffer.size)
    {
        kprintf("[_msc_dev FAIL 3 !]\n");
        goto fail;
    }

    if (configuration[5] == 0u)
    {
        kprintf("[_msc_dev FAIL 4 !]\n");
        goto fail;
    }

    configuration_length = descriptor_total_length;

    /* NOTE:
     * Walk the configuration descriptors.
     *
     * USB interface descriptor:
     *   bLength             offset 0
     *   bDescriptorType     offset 1
     *   bInterfaceNumber    offset 2
     *   bAlternateSetting   offset 3
     *   bNumEndpoints       offset 4
     *   bInterfaceClass     offset 5
     *   bInterfaceSubClass  offset 6
     *   bInterfaceProtocol  offset 7
     *
     * USB endpoint descriptor:
     *   bEndpointAddress    offset 2
     *   bmAttributes        offset 3
     *   wMaxPacketSize      offset 4
     *
     * Descriptor type 0x04 = interface.
     * Descriptor type 0x05 = endpoint.
     *
     * Select the first matching interface/alternate setting
     * containing both a bulk IN and a bulk OUT endpoint.
     */
    xhci_zero(&iface, sizeof(iface));
    xhci_zero(&candidate, sizeof(candidate));

    offset = 0;

    while (offset < configuration_length)
    {
        if (configuration_length - offset < 2u)
        {
            kprintf("[_msc_dev FAIL 5 !]\n");
            goto fail;
        }

        descriptor_length = configuration[offset];
        descriptor_type = configuration[offset + 1u];


        if (descriptor_length < 2u ||
            descriptor_length >
                configuration_length - offset)
        {
            kprintf("[_msc_dev FAIL 6 !]\n");
            goto fail;
        }

        if (descriptor_type == 0x04u)
        {
            if (descriptor_length < 9u)
            {
                kprintf("[_msc_dev FAIL 7 !]\n");
                goto fail;
            }

            if (interface_active &&
                candidate.interface_class == USB_MSC_CLASS &&
                candidate.interface_subclass ==
                    USB_MSC_SUBCLASS_SCSI &&
                candidate.interface_protocol ==
                    USB_MSC_PROTOCOL_BOT &&
                have_bulk_in &&
                have_bulk_out)
            {
                iface = candidate;
                interface_found = true;
                break;
            }


            xhci_zero(&candidate, sizeof(candidate));

            interface_active = true;
            have_bulk_in = false;
            have_bulk_out = false;

            candidate.configuration_value = configuration[5];
            candidate.interface_number = configuration[offset + 2u];
            candidate.alternate_setting = configuration[offset + 3u];

            candidate.interface_class = configuration[offset + 5u];
            candidate.interface_subclass = configuration[offset + 6u];
            candidate.interface_protocol = configuration[offset + 7u];

            offset += descriptor_length;
            continue;
        }


        if (descriptor_type == 0x05u &&
            interface_active &&
            candidate.interface_class == USB_MSC_CLASS &&
            candidate.interface_subclass == USB_MSC_SUBCLASS_SCSI &&
            candidate.interface_protocol == USB_MSC_PROTOCOL_BOT)
        {
            if (descriptor_length < 7u)
            {
                kprintf("[_msc_dev FAIL 8 !]\n");
                goto fail;
            }

            endpoint_attributes =
                configuration[offset + 3u] & 0x03u;


            if (endpoint_attributes == 0x02u)
            {
                uint8_t address;

                address = configuration[offset + 2u];

                endpoint_max_packet =
                    (uint32_t)xhci_usb_le16(
                        configuration + offset + 4u
                    ) & 0x07FFu;


                if ((address & 0x0Fu) != 0u &&
                    endpoint_max_packet != 0u)
                {
                    if ((address & 0x80u) != 0u)
                    {
                        if (!have_bulk_in)
                        {
                            candidate.bulk_in_endpoint = address;
                            candidate.bulk_in_max_packet =
                                (uint16_t)endpoint_max_packet;

                            have_bulk_in = true;
                        }
                    }
                    else
                    {
                        if (!have_bulk_out)
                        {
                            candidate.bulk_out_endpoint = address;
                            candidate.bulk_out_max_packet =
                                (uint16_t)endpoint_max_packet;

                            have_bulk_out = true;
                        }
                    }
                }
            }
        }

        offset += descriptor_length;
    }


    if (!interface_found &&
        interface_active &&
        candidate.interface_class == USB_MSC_CLASS &&
        candidate.interface_subclass == USB_MSC_SUBCLASS_SCSI &&
        candidate.interface_protocol == USB_MSC_PROTOCOL_BOT &&
        have_bulk_in &&
        have_bulk_out)
    {
        iface = candidate;
        interface_found = true;
    }

    if (!interface_found)
    {
        kprintf("[_msc_dev FAIL 9 !]\n");
        goto fail;
    }


    if (iface.configuration_value == 0u ||
        iface.bulk_in_endpoint == 0u ||
        (iface.bulk_in_endpoint & 0x80u) == 0u ||
        (iface.bulk_out_endpoint & 0x80u) != 0u ||
        (iface.bulk_in_endpoint & 0x0Fu) == 0u ||
        (iface.bulk_out_endpoint & 0x0Fu) == 0u ||
        iface.bulk_in_max_packet == 0u ||
        iface.bulk_out_max_packet == 0u)
    {
        kprintf("[_msc_dev FAIL A !]\n");
        goto fail;
    }


    if (!xhci_configure_bulk_endpoint(
            controller_index,
            slot_id,
            iface.bulk_in_endpoint,
            iface.bulk_in_max_packet))
    {
        kprintf("[_msc_dev FAIL B !]\n");
        goto fail;
    }

    endpoint_in_configured = true;

    if (!xhci_configure_bulk_endpoint(
            controller_index,
            slot_id,
            iface.bulk_out_endpoint,
            iface.bulk_out_max_packet))
    {
        kprintf("[_msc_dev FAIL C !]\n");
        goto fail;
    }

    endpoint_out_configured = true;


    if (!xhci_submit_hid_control_request(
            xhci_device,
            0x00u,
            USB_REQUEST_SET_CONFIGURATION,
            iface.configuration_value,
            0u,
            &status_trb_address))
    {
        kprintf("[_msc_dev FAIL D !]\n");
        goto fail;
    }

    if (!xhci_wait_hid_control_request(
            xhci_device,
            status_trb_address))
    {
        kprintf("[_msc_dev FAIL E !]\n");
        goto fail;
    }

    xhci_device->configuration_value =
        iface.configuration_value;


    if (iface.alternate_setting != 0u)
    {
        if (!xhci_submit_set_interface(
                xhci_device,
                iface.interface_number,
                iface.alternate_setting))
        {
            kprintf("[_msc_dev FAIL F !]\n");
            goto fail;
        }
    }


    record->device.present = true;

    record->device.controller_index =
        (uint8_t)controller_index;

    record->device.slot_id = slot_id;

    record->device.configuration_value =
        iface.configuration_value;

    record->device.interface_number =
        iface.interface_number;

    record->device.interface_class =
        iface.interface_class;

    record->device.interface_subclass =
        iface.interface_subclass;

    record->device.interface_protocol =
        iface.interface_protocol;


    msc_status = usb_msc_init(
        &record->msc,
        &record->device,
        iface.interface_number,
        iface.bulk_in_endpoint,
        iface.bulk_in_max_packet,
        iface.bulk_out_endpoint,
        iface.bulk_out_max_packet,
        usb_msc_xhci_bulk_transfer,
        &record->transport
    );

    if (msc_status != USB_MSC_OK)
    {
        kprintf("[_msc_dev FAIL F+ !]\n");
        goto fail;
    }

    record->state = USB_MSC_RECORD_INITIALIZED;

    fas_status = usb_msc_register_fas(
        &record->msc,
        &record->fas_device_id
    );

    if (fas_status != FAS_OK)
    {
        kprintf("[_msc_dev FAIL F++ !]\n");
        goto fail;
    }

    record->state = USB_MSC_RECORD_REGISTERED;

    xhci_device->configured = true;

    // kprintf(
    //     "USB MSC regist.: contr.=%u slot=%u FAS=%u\n",
    //     controller_index,
    //     slot_id,
    //     record->fas_device_id
    // );

    goto done;

fail:

    if (record != NULL)
    {

        preserve_record = false;

        if (!preserve_record)
            memset(record, 0, sizeof(*record));
    }

    (void)endpoint_in_configured;
    (void)endpoint_out_configured;

done:

    if (xhci_get_active_controller() != previous_controller)
        (void)xhci_select_controller(previous_controller);

    return record != NULL &&
           record->state == USB_MSC_RECORD_REGISTERED;
}

//END USB_MSC


//BEGIN HACK
#define USB_MAX_INIT_RETRIES    4u
//#define USB_BAD_ROOT_PORT_MAGIC 0xDEADBEEFu
#define USB_BAD_ROOT_PORT_WORDS 8u
static uint32_t usb_bad_root_ports[USB_MAX_XHCI_CONTROLLERS][USB_BAD_ROOT_PORT_WORDS];


static bool usb_root_port_is_bad(
    uint32_t controller_index,
    uint8_t port_id
)
{
    uint32_t index;
    uint32_t bit;

    if (port_id == 0)
        return false;

    index =
    (uint32_t)(port_id - 1u) / 32u;

    bit =
    (uint32_t)(port_id - 1u) % 32u;

    if (index >= USB_BAD_ROOT_PORT_WORDS)
        return false;

    return
    (

    usb_bad_root_ports[controller_index][index]
    & (1u << bit)) != 0;
}

static void usb_mark_root_port_bad(
    uint32_t controller_index,
    uint8_t port_id
)
{
    uint32_t index;
    uint32_t bit;

    if (port_id == 0)   return;

    index = (uint32_t)(port_id - 1u) / 32u;
    bit   = (uint32_t)(port_id - 1u) % 32u;

    if (index >= USB_BAD_ROOT_PORT_WORDS)   return;

    usb_bad_root_ports[controller_index][index]
    |= (1u << bit);

    kprintf("USB P%u turned into DEADBEEF\n", port_id);  // 🪦 + 🥩
}

static void usb_unmark_root_port_bad(
    uint32_t controller_index,
    uint8_t port_id
)
{
    uint32_t index;
    uint32_t bit;

    if (port_id == 0)
        return;

    index = (uint32_t)(port_id - 1u) / 32u;
    bit = (uint32_t)(port_id - 1u) % 32u;

    if (index >= USB_BAD_ROOT_PORT_WORDS)
        return;

    usb_bad_root_ports[controller_index][index]
        &= ~(1u << bit);
}
//END HACK

static USB_DEVICE_TYPE usb_classify_interface_configuration(
    const XHCI_DEVICE *device
)
{
    static uint8_t configuration[4096];

    uint16_t total_length;
    uint16_t offset;
    uint8_t descriptor_length;
    uint8_t descriptor_type;
    uint8_t interface_class;

    bool found_hid;
    bool found_mass_storage;
    bool found_hub;

    if (device == 0)
        return USB_DEVICE_TYPE_UNKNOWN;

    if (!xhci_get_configuration_descriptor(
        device->slot_id,
        0,
        configuration,
        sizeof(configuration)))
    {
        kprintf(
            "[USB CLASS CFG DESC FAIL slot=%u]",
            device->slot_id
        );

        return USB_DEVICE_TYPE_OTHER;
    }

    if (configuration[0] < 9u ||
        configuration[1] != 0x02u)
    {
        kprintf(
            "[USB CLASS CFG INVALID slot=%u]",
            device->slot_id
        );

        return USB_DEVICE_TYPE_OTHER;
    }

    total_length =
        (uint16_t)configuration[2] |
        ((uint16_t)configuration[3] << 8);

    if (total_length < 9u ||
        total_length > sizeof(configuration))
    {
        kprintf(
            "[USB CLASS CFG LENGTH slot=%u len=%u]",
            device->slot_id,
            total_length
        );

        return USB_DEVICE_TYPE_OTHER;
    }

    found_hid = false;
    found_mass_storage = false;
    found_hub = false;

    offset = 9u;

    while (offset < total_length)
    {
        if ((total_length - offset) < 2)
            return USB_DEVICE_TYPE_OTHER;

        descriptor_length =
            configuration[offset];

        descriptor_type =
            configuration[offset + 1u];

        if (descriptor_length < 2u ||
            descriptor_length >
            (total_length - offset))
        {
            return USB_DEVICE_TYPE_OTHER;
        }

        if (descriptor_type == 0x04u)
        {
            if (descriptor_length < 9u)
                return USB_DEVICE_TYPE_OTHER;

            interface_class =
                configuration[offset + 5u];

            if (interface_class ==
                USB_DEVICE_CLASS_HUB)
            {
                found_hub = true;
            }
            else if (interface_class ==
                     USB_DEVICE_CLASS_MASS_STORAGE)
            {
                found_mass_storage = true;
            }
            else if (interface_class ==
                     USB_DEVICE_CLASS_HID)
            {
                found_hid = true;
            }
        }

        offset =
            (uint16_t)(offset + descriptor_length);
    }

    if (found_hub)
        return USB_DEVICE_TYPE_HUB;

    if (found_mass_storage)
        return USB_DEVICE_TYPE_MASS_STORAGE;

    if (found_hid)
        return USB_DEVICE_TYPE_HID;

    return USB_DEVICE_TYPE_OTHER;
}

static USB_DEVICE_TYPE usb_classify_device(
    const XHCI_DEVICE *device
)
{
    USB_DEVICE_TYPE type;

    if (device == 0)
        return USB_DEVICE_TYPE_UNKNOWN;

    if (device->device_class ==
        USB_DEVICE_CLASS_HUB)
    {
        return USB_DEVICE_TYPE_HUB;
    }

    if (device->device_class ==
        USB_DEVICE_CLASS_MASS_STORAGE)
    {
        return USB_DEVICE_TYPE_MASS_STORAGE;
    }

    if (device->device_class ==
        USB_DEVICE_CLASS_HID)
    {
        return USB_DEVICE_TYPE_HID;
    }

    if (device->device_class ==
        USB_DEVICE_CLASS_PER_INTERFACE)
    {
        type =
            usb_classify_interface_configuration(
                device
            );

        return type;
    }

    return USB_DEVICE_TYPE_OTHER;
}

static void *usb_mmio_map_identity(
    uint64_t physical,
    uint32_t length
)
{
    uint64_t end;

    if (physical > 0xFFFFFFFFull)
    {
        kprintf("USB: mmio_map physical > 0xFFFFFFFFull\n");
        return 0;
    }

    if (length == 0)
    {
        kprintf("USB: mmio_map length == 0\n");
        return 0;
    }

    end = physical + (uint64_t)length;

    if (end < physical)
    {
        kprintf("USB: mmio_map end < physical\n");
        return 0;
    }

    if (end > 0x100000000ull)
    {
        kprintf("USB: mmio_map end > 0x100000000ull\n");
        return 0;
    }

    return (void *)(uintptr_t)physical; // 32-bit no-paging architecture
}

static void usb_mmio_unmap_identity(    // TODO ???
    void *address,
    uint32_t length
)
{
    (void)address;
    (void)length;
}

//NOTE: two xhci controller; original version. TODO
static uint32_t usb_find_xhci_controllers(void)
{
    uint32_t i;
    uint32_t count;
    const PCI_DEVICE *device;

    count = 0;

    for (i = 0; i < pci_get_device_count(); ++i)
    {
        device = pci_get_device(i);

        if (device == 0)
            continue;

        if (!pci_class_match(
                device,
                PCI_CLASS_SERIAL_BUS,
                PCI_SUBCLASS_USB,
                PCI_PROGIF_XHCI))
        {
            continue;
        }

        if (count >= USB_MAX_XHCI_CONTROLLERS)
            break;

        usb_xhci_pci_devices[count] = device;

        // kprintf(
        //     "USB: found xHCI[%u] PCI=%02x:%02x.%u VID=%04x DID=%04x\n",
        //     count,
        //     device->bus,
        //     device->device,
        //     device->function,
        //     device->vendor_id,
        //     device->device_id
        // );

        ++count;
    }

    return count;
}
// TODO

static void usb_clear_devices(void)
{
    uint32_t i;

    usb_device_count = 0;

    for (i = 0; i < USB_MAX_DEVICES; ++i)
    {
        usb_devices[i].present = false;
        usb_devices[i].address = 0;
        usb_devices[i].speed = 0;
        usb_devices[i].max_packet_size = 0;

        usb_devices[i].vendor_id = 0;
        usb_devices[i].product_id = 0;

        usb_devices[i].device_class =
        USB_DEVICE_CLASS_PER_INTERFACE;

        usb_devices[i].device_subclass = 0;
        usb_devices[i].device_protocol = 0;

        usb_devices[i].configuration_value = 0;

        usb_devices[i].interface_number = 0;

        usb_devices[i].interface_class = 0;
        usb_devices[i].interface_subclass = 0;
        usb_devices[i].interface_protocol = 0;

        usb_devices[i].hid_type = 0;

        usb_devices[i].interrupt_in_endpoint = 0;
        usb_devices[i].interrupt_in_max_packet = 0;
    }
}

static bool usb_record_hid_devices(
    uint8_t slot_id
)
{
    const XHCI_DEVICE *device;

    uint32_t i;

    if (slot_id == 0)
        return false;

    device =
    xhci_get_device(slot_id);

    if (device == 0)
        return false;

    if (!device->allocated)
        return false;

    if (!device->configured)
        return false;

    if (device->hid_interface_count == 0)
        return false;

    if (device->hid_interface_count >
        XHCI_MAX_HID_INTERFACES)
    {
        return false;
    }

    for (i = 0;
         i < device->hid_interface_count;
    ++i)
         {
             const XHCI_HID_ENDPOINT *endpoint;
             const XHCI_HID_INTERFACE *interface_info;
             USB_DEVICE *usb_device;

             endpoint =
             &device->hid_endpoints[i];

             interface_info =
             &device->hid_interfaces[i];

             if (!endpoint->present)
                 continue;

             if (!endpoint->configured)
                 continue;

             /*
              * We only expose keyboard and mouse.
              *
              * Ignore all other HID interfaces.
              */
             if (endpoint->type !=
                 XHCI_HID_DEVICE_KEYBOARD &&
                 endpoint->type !=
                 XHCI_HID_DEVICE_MOUSE)
             {
                 continue;
             }

             if (usb_device_count >=
                 USB_MAX_DEVICES)
             {
                 return false;
             }

             usb_device =
             &usb_devices[usb_device_count];

             usb_device->present =
             true;

             usb_device->address =
             device->address;

             usb_device->slot_id =
             device->slot_id;

             usb_device->speed =
             device->speed;

             usb_device->max_packet_size =
             device->max_packet_size0;

             usb_device->vendor_id =
             device->vendor_id;

             usb_device->product_id =
             device->product_id;

             usb_device->device_class =
             device->device_class;

             usb_device->device_subclass =
             device->device_subclass;

             usb_device->device_protocol =
             device->device_protocol;

             usb_device->configuration_value =
             device->configuration_value;

             usb_device->interface_number =
             interface_info->interface_number;

             usb_device->interface_class =
             interface_info->interface_class;

             usb_device->interface_subclass =
             interface_info->interface_subclass;

             usb_device->interface_protocol =
             interface_info->interface_protocol;

             //NOTE: xHCI resolves the generic proto=00 HID report into KEYBOARD or MOUSE, and USB.c records that resolved result.
             //      The existing code already has the resolved type at exactly this point via endpoint->type.
             usb_device->hid_type =
             endpoint->type;

             usb_device->interrupt_in_endpoint =
             endpoint->endpoint_address;

             usb_device->interrupt_in_max_packet =
             endpoint->max_packet_size;

             usb_device->controller_index =
             (uint8_t)xhci_get_active_controller();

             ++usb_device_count;

         }

         return true;

}

static bool usb_enumerate_device(
    uint8_t port_id,
    uint8_t *slot_id_out
)
{
    XHCI_PORT_STATE port;
    XHCI_DEVICE *device;
    uint8_t slot_id;
    uint8_t descriptor[18];
    USB_DEVICE_TYPE type;

    if (slot_id_out == 0)
        return false;

    *slot_id_out = 0;

    if (port_id == 0)
        return false;

    if (!xhci_get_port_state(
        port_id,
        &port))
    {
        kprintf("USB P%u PORT!\n", port_id);
        return false;
    }

    if (!port.connected)
        return false;

    if (!xhci_reset_port(
        port_id))
    {
        kprintf("USB P%u RESET!\n", port_id);
        return false;
    }

    if (!xhci_get_port_state(
        port_id,
        &port))
    {
        return false;
    }

    if (!port.connected || !port.enabled)
    {
        kprintf("USB P%u NOENABLE\n", port_id);
        return false;
    }

    if (port.speed == XHCI_PORT_SPEED_UNKNOWN)
    {
        kprintf("USB P%u NOSPEED\n", port_id);
        return false;
    }

    if (!xhci_enable_slot(
        &slot_id))
    {
        kprintf("USB P%u SLOT!\n", port_id);
        return false;
    }

    if (!xhci_address_device(
        slot_id,
        port_id,
        port.speed))
    {

        kprintf("USB P%u ADDR FAIL timeout=%u\n", port_id, xhci_address_device_timed_out());
        return false;
    }

    if (!xhci_get_device_descriptor(
        slot_id,
        descriptor,
        sizeof(descriptor)))
    {
        kprintf("USB P%u DESC!\n", port_id);

        (void)xhci_release_slot(slot_id);
        return false;
    }

    device =
        xhci_get_device(slot_id);

    if (device == 0)
    {
        kprintf("USB P%u DEVICE!\n", port_id);
        return false;
    }

    type =
        usb_classify_device(device);

    if (xhci_transfer_timed_out())
        return false;

    if (type == USB_DEVICE_TYPE_HUB)
    {
        device->is_hub = true;

        if (!xhci_configure_hub(
            slot_id))
        {
            kprintf("USB P%u HUB CFG!\n", port_id);

            if (xhci_transfer_timed_out())
            {
                kprintf("USB P%u HUB xhci_transfer_timed_out!\n", port_id);
                return false;
            }

            (void)xhci_release_slot(slot_id);
            {
                kprintf("USB P%u HUB xhci_release_slot!\n", port_id);
                return false;
            }
        }

        *slot_id_out = slot_id;
        return true;
    }

    if (type == USB_DEVICE_TYPE_MASS_STORAGE)
    {
        uint32_t controller_index;

        controller_index = xhci_get_active_controller();

        if (!usb_initialize_msc_device(
            controller_index,
            slot_id,
            port_id,
            0u,
            0u))
        {
            kprintf("USB P%u MSC INIT FAILED\n", port_id);

            if (!xhci_address_device_timed_out() &&
                !xhci_transfer_timed_out())
            {
                (void)xhci_release_slot(slot_id);
            }

            return false;
        }

        *slot_id_out = slot_id;
        return true;
    }

    if (type != USB_DEVICE_TYPE_HID)
    {
        //NOTE:P9 kprintf("USB P%u CLASS %02x SKIP\n", port_id, device->device_class);

        (void)xhci_release_slot(slot_id);
        return true;
    }

    if (!xhci_configure_device(
        slot_id))
    {
        kprintf("USB P%u CFG!\n", port_id);

        if (xhci_transfer_timed_out())
        {
            kprintf("USB P%u xhci_transfer_timed_out!\n", port_id);
            return false;
        }

        (void)xhci_release_slot(slot_id);
        {
            kprintf("USB P%u xhci_release_slot!\n", port_id);
            return false;
        }
    }

    if (!usb_record_hid_devices(
        slot_id))
    {
        kprintf("USB P%u NOHID!\n", port_id);

        (void)xhci_release_slot(slot_id);
        return false;
    }

    *slot_id_out = slot_id;
    return true;
}

// Forward declare
static bool usb_enumerate_hub_port(
    uint8_t hub_slot_id,
    uint8_t hub_port_id
);

// NOTE: Initial enumeration should work without a previously received interrupt bitmap.
static bool usb_enumerate_hub(uint8_t hub_slot_id)
{
    const XHCI_DEVICE *hub;
    uint8_t port_id;

    hub = xhci_get_device(hub_slot_id);

    if (hub == 0)
    {
        kprintf("usb_enum_hub ERROR 0 !\n");
        return false;
    }

    if (!hub->is_hub || !hub->configured)
    {
        kprintf("usb_enum_hub ERROR 1 !\n");
        return false;
    }

    for (port_id = 1u; port_id <= hub->hub_port_count; ++port_id)
    {
        if (!usb_enumerate_hub_port(hub_slot_id, port_id))
        {
            kprintf("usb_enum_hub slot=%u P%u ENUM FAIL\n", hub_slot_id, port_id);

            if (xhci_address_device_timed_out() || xhci_transfer_timed_out())
            {
                kprintf("usb_enum_hub ERROR 2 !\n");
                return false;
            }
        }
    }

    return true;
}

static bool usb_enumerate_hub_port(
    uint8_t hub_slot_id,
    uint8_t hub_port_id
)
{
    const XHCI_DEVICE *hub;
    XHCI_HUB_PORT_STATE port;
    XHCI_DEVICE *device;
    USB_DEVICE_TYPE type;

    uint8_t slot_id;
    uint8_t descriptor[18];

    bool slot_allocated;
    bool result;

    slot_id = 0;
    slot_allocated = false;
    result = false;


    hub = xhci_get_device(hub_slot_id);

    if (hub == 0 ||
        !hub->is_hub ||
        !hub->configured)
    {
        return false;
    }

    if (hub_port_id == 0 || hub_port_id > hub->hub_port_count)
    {
        kprintf(
            "[HUB INVALID PORT s=%u p=%u count=%u]\n",
            hub_slot_id,
            hub_port_id,
            hub->hub_port_count
        );

        return false;
    }

    //BEGIN POWER
    if (!xhci_hub_power_port(
        hub_slot_id,
        hub_port_id))
    {
        kprintf(
            "[HUB POWER INIT FAIL s=%u p=%u]\n",
            hub_slot_id,
            hub_port_id
        );

        return false;
    }
    //END POWER

    if (!xhci_hub_get_port_state(
        hub_slot_id,
        hub_port_id,
        &port))
    {
        kprintf("[HUB STAT Nr.1 s=%u p=%u]", hub_slot_id, hub_port_id);
        return false;
    }

    if (!port.connected)
        return true;

    if (!xhci_hub_reset_port(
        hub_slot_id,
        hub_port_id,
        &port))
    {
        kprintf(
            "USB HUB slot=%u P%u RESET!\n",
            hub_slot_id,
            hub_port_id
        );

        return false;
    }

    if (!xhci_hub_get_port_state(
        hub_slot_id,
        hub_port_id,
        &port))
    {
        kprintf(
            "[HUB STAT Nr.2 s=%u p=%u]",
            hub_slot_id,
            hub_port_id
        );

        return false;
    }

    if (!port.connected ||
        !port.enabled ||
        port.speed == XHCI_PORT_SPEED_UNKNOWN)
    {
        return false;
    }

    if (!xhci_enable_slot(&slot_id))
    {
        kprintf(
            "USB HUB slot=%u P%u SLOT!\n",
            hub_slot_id,
            hub_port_id
        );

        return false;
    }

    if (slot_id == 0)
    {
        kprintf(
            "USB HUB slot=%u P%u INVALID SLOT!\n",
            hub_slot_id,
            hub_port_id
        );

        return false;
    }

    slot_allocated = true;

    if (!xhci_address_device_path(
        slot_id,
        hub->root_port_id,
        hub_slot_id,
        hub_port_id,
        port.speed))
    {
        kprintf(
            "USB HUB slot=%u P%u ADDR!\n",
            hub_slot_id,
            hub_port_id
        );

        if (xhci_address_device_timed_out() ||
            xhci_transfer_timed_out())
        {
            goto fatal_failure;
        }

        goto ordinary_failure;
    }

    if (!xhci_get_device_descriptor(
        slot_id,
        descriptor,
        sizeof(descriptor)))
    {
        kprintf(
            "USB HUB slot=%u P%u DESC!\n",
            hub_slot_id,
            hub_port_id
        );

        if (xhci_transfer_timed_out())
            goto fatal_failure;

        goto ordinary_failure;
    }

    device = xhci_get_device(slot_id);

    if (device == 0)
        goto ordinary_failure;

    type = usb_classify_device(device);

    if (xhci_transfer_timed_out())
        goto fatal_failure;

    if (type == USB_DEVICE_TYPE_HUB)
    {
        device->is_hub = true;

        if (!xhci_configure_hub(slot_id))
        {
            if (xhci_address_device_timed_out() || xhci_transfer_timed_out())
            {
                goto fatal_failure;
            }

            goto ordinary_failure;
        }

        hub = xhci_get_device(hub_slot_id);

        if (hub == 0)
        {
            goto ordinary_failure;
        }

        if ((uint32_t)hub_port_id >
            sizeof(hub->child_slot_id) /
            sizeof(hub->child_slot_id[0]))
        {
            kprintf(
                "USB HUB child index out of range "
                "slot=%u port=%u\n",
                hub_slot_id,
                hub_port_id
            );

            goto ordinary_failure;
        }

        ((XHCI_DEVICE *)hub)->child_slot_id[hub_port_id - 1u] = slot_id;

        slot_allocated = false;

        if (!usb_enumerate_hub(slot_id))
        {
            if (xhci_address_device_timed_out() ||
                xhci_transfer_timed_out())
            {
                goto fatal_failure;
            }

            return true;
        }

        return true;
    }

    if (type == USB_DEVICE_TYPE_MASS_STORAGE)
    {
        uint32_t controller_index;

        controller_index = xhci_get_active_controller();

        if (!usb_initialize_msc_device(
            controller_index,
            slot_id,
            0u,
            hub_slot_id,
            hub_port_id))
        {
            kprintf(
                "USB HUB slot=%u P%u MSC INIT FAILED\n",
                hub_slot_id,
                hub_port_id
            );

            result = false;
            goto cleanup;
        }

        slot_allocated = false;
        result = true;
        goto cleanup;
    }

    if (type != USB_DEVICE_TYPE_HID)
    {
        result = true;
        goto cleanup;
    }

    if (!xhci_configure_device(slot_id))
    {
        kprintf(
            "USB HUB slot=%u P%u HID CFG!\n",
            hub_slot_id,
            hub_port_id
        );

        if (xhci_transfer_timed_out())
            goto fatal_failure;

        goto ordinary_failure;
    }

    if (!usb_record_hid_devices(slot_id))
    {
        kprintf(
            "USB HUB slot=%u P%u HID RECORD!\n",
            hub_slot_id,
            hub_port_id
        );

        if (xhci_transfer_timed_out())
            goto fatal_failure;

        goto ordinary_failure;
    }

    //kprintf("USB HUB slot=%u P%u HID OK route=%05x\n", hub_slot_id, hub_port_id, device->route_string);

    hub = xhci_get_device(hub_slot_id);

    if (hub == 0)
        goto ordinary_failure;

    if ((uint32_t)hub_port_id > sizeof(hub->child_slot_id) / sizeof(hub->child_slot_id[0]))
    {
        kprintf("USB HUB: child slot index out of range hub=%u port=%u\n", hub_slot_id, hub_port_id);

        goto ordinary_failure;
    }

    ((XHCI_DEVICE *)hub)->child_slot_id[hub_port_id - 1u] = slot_id;

    return true;


ordinary_failure:

    result = false;

cleanup:
    if (slot_allocated)
    {
        if (xhci_address_device_timed_out() ||
            xhci_transfer_timed_out())
        {
            goto fatal_failure;
        }

        if (!xhci_release_slot(slot_id))
        {
            kprintf(
                "USB: failed to release slot %u\n",
                slot_id
            );

            return false;
        }

        slot_allocated = false;
    }

    return result;

fatal_failure:

    return false;
}


static bool usb_enumerate_root_ports(uint8_t *bad_port_out)
{
    uint16_t port_number;

    if (bad_port_out == 0)
    {
        kprintf("usb_enumerate_root_ports ERROR 0 !\n");
        return false;
    }

    *bad_port_out = 0;

    for (port_number = 1u; port_number <= xhci_get_port_count(); ++port_number)
    {
        uint8_t port_id = (uint8_t)port_number;
        XHCI_PORT_STATE port;
        uint8_t slot_id;

        if (usb_root_port_is_bad(xhci_get_active_controller(), port_id))
        {
            kprintf("usb_enumerate_root_ports usb_root_port_is_bad !\n");
            continue;
        }

        if (!xhci_get_port_state(port_id, &port))
        {
            kprintf("usb_enumerate_root_ports !xhci_get_port_state !\n");
            continue;
        }

        if (!port.connected)
            continue;


        //DE-BUG
        // kprintf(
        //     "XHCI P%u: CCS=%u PED=%u SPEED=%u\n",
        //     port_id,
        //     port.connected,
        //     port.enabled,
        //     port.speed
        // );
        //DE-BUG
        //NOTE: no output in QEMU+UEFI version (xHCI failed before with "USB: xHCI[0] init FAILED "); in QEMU+BIOS: XHCI P1: CCS=1 PED=1 SPEED=4 and XHCI P2: CCS=0 PED=0 SPEED=0
        // if (!port.connected)
        // {
        //     kprintf(" u._e._r._p. !p..c. ! ");  // NOTE: i get this message several times in my (working) BIOS+QEMU version; but i do not get this on (not working) UEFI-QEMU version!
        //     continue;
        // }

        if (!usb_enumerate_device(port_id, &slot_id))
        {
            if (xhci_address_device_timed_out() || xhci_transfer_timed_out())
            {
                *bad_port_out = port_id;    // TODO refactor this!

                kprintf("usb_enumerate_root_ports ERROR 1 !\n");
                return false;
            }

            continue;
        }

        if (slot_id != 0)
        {
            XHCI_DEVICE *device;

            device = xhci_get_device(slot_id);

            if (device != 0 && device->is_hub && device->configured)
            {

                if (!usb_enumerate_hub(slot_id))
                {
                    if (xhci_address_device_timed_out() || xhci_transfer_timed_out())
                    {
                        *bad_port_out = port_id;

                        kprintf("usb_enumerate_root_ports ERROR 2 !\n");
                        return false;
                    }
                }
            }
        }
    }

    return true;
}

/*
NOTE: a USB stick on a root port causes Address Device to time out. //BUG future fix.
The timeout triggers the controller restart and the temporary bad-port mechanism.
The other root-port devices recover because the failing port is skipped during the recovery pass.
The HACK then explicitly retries the saved port after recovery. That second attempt appears to succeed...
*/
static bool usb_init_one_controller(uint32_t controller_index, const PCI_DEVICE *controller)
{
    uint8_t bad_port;
    uint8_t retry;
    uint8_t retry_port;
    bool retry_port_attempted;
    uint32_t devices_before;

    uint16_t port_number;
    bool any_connected_port;
    bool port_scan_ok;
    XHCI_PORT_STATE port_state;

    if (controller == 0 || controller_index >= USB_MAX_XHCI_CONTROLLERS)    return false;
    if (!xhci_select_controller(controller_index))                          return false;

    devices_before = usb_device_count;

    retry_port = 0;
    retry_port_attempted = false;

    // DEADBEEF HACK
    for (retry = 0; retry < USB_MAX_INIT_RETRIES; ++retry)
    {
        usb_xhci_initialized[controller_index] = false;

        if (!xhci_init(controller, usb_mmio_map_identity, usb_mmio_unmap_identity))
        {
            kprintf("USB: xHCI[%u] init FAILED\n", controller_index);
            usb_xhci_initialized[controller_index] = false;
            return false;
        }

        usb_xhci_initialized[controller_index] = true;

        any_connected_port = false;
        port_scan_ok = true;

        for (port_number = 1u; port_number <= xhci_get_port_count(); ++port_number)
        {
            if (!xhci_get_port_state((uint8_t)port_number, &port_state))
            {
                port_scan_ok = false;
                kprintf("USB xHCI[%u]: cannot read port %u\n", controller_index, port_number);
                continue;
            }

            if (port_state.connected)
                any_connected_port = true;
        }

        if (port_scan_ok && !any_connected_port)
        {
            kprintf("USB xHCI[%u]: initialized; no connected devices yet\n", controller_index);
            return true;
        }

        if (usb_enumerate_root_ports(&bad_port))
        {
            if (retry_port != 0 && !retry_port_attempted)
            {
                uint8_t retry_slot;
                XHCI_DEVICE *retry_device;
                bool retry_ok;

                retry_port_attempted = true;

                usb_unmark_root_port_bad(controller_index, retry_port);

                retry_ok = usb_enumerate_device(retry_port, &retry_slot);

                if (retry_ok && retry_slot != 0)
                {
                    retry_device = xhci_get_device(retry_slot);

                    if (retry_device != 0 && retry_device->is_hub && retry_device->configured)
                    {
                        retry_ok = usb_enumerate_hub(retry_slot);
                    }
                }

                if (retry_ok)   return true;

                usb_mark_root_port_bad(controller_index, retry_port);

                usb_device_count = devices_before;

                if (!xhci_shutdown())   return false;

                usb_xhci_initialized[controller_index] = false;

                continue;
            }

            if (retry != 0) kprintf("USB xHCI[%u] recovered after %u restarts\n", controller_index, retry);

            return true;
        }

        if (bad_port == 0)  return true; // Enumeration stopped without identifying a root port to retry. Keep this controller initialized.


        retry_port = bad_port; // Save the failed root port so it can be retried once after the controller has recovered.

        usb_mark_root_port_bad(controller_index, bad_port);

        usb_device_count = devices_before; // Remove only records appended during this controller's current enumeration attempt. Keep other controllers' devices.

        if (!xhci_shutdown())
        {
            kprintf("USB xHCI[%u] shutdown before retry FAILED\n", controller_index);
            return false;
        }

        usb_xhci_initialized[controller_index] = false;
    }

    kprintf("USB xHCI[%u] exhausted initialization retries\n", controller_index);

    return false;
}

void usb_init(void)
{
    uint32_t i;
    uint32_t found;

    usb_clear_devices();

    usb_xhci_controller_count = 0;

    for (i = 0; i < USB_MAX_XHCI_CONTROLLERS; ++i)
    {
        usb_xhci_pci_devices[i] = 0;
        usb_xhci_initialized[i] = false;
    }

    found = usb_find_xhci_controllers();
    usb_xhci_controller_count = found;

    if (found == 0)
    {
        kprintf("USB: no xHCI controllers found\n");
        return;
    }

    for (i = 0; i < found; ++i)
    {
        if (!usb_init_one_controller(i, usb_xhci_pci_devices[i]))
        {
            // One controller failing must not prevent trying the other controller.
            kprintf("USB: xHCI[%u] unavailable; continuing\n", i);
        }
    }
}

uint32_t usb_get_device_count(void)
{
    return usb_device_count;
}

const USB_DEVICE *usb_get_device(
    uint32_t index
)
{
    if (index >= usb_device_count)
        return 0;

    if (!usb_devices[index].present)
        return 0;

    return &usb_devices[index];
}

bool usb_keyboard_present(void)
{
    uint32_t i;

    for (i = 0; i < usb_device_count; ++i)
    {
        if (!usb_devices[i].present)
            continue;

        if (usb_devices[i].interface_class !=
            USB_INTERFACE_CLASS_HID)
        {
            continue;
        }

        if (usb_devices[i].hid_type ==
            XHCI_HID_DEVICE_KEYBOARD)
        {
            return true;
        }
    }

    return false;
}

bool usb_mouse_present(void)
{
    uint32_t i;

    for (i = 0; i < usb_device_count; ++i)
    {
        if (!usb_devices[i].present)
            continue;

        if (usb_devices[i].interface_class !=
            USB_INTERFACE_CLASS_HID)
        {
            continue;
        }

        if (usb_devices[i].hid_type ==
            XHCI_HID_DEVICE_MOUSE)
        {
            return true;
        }
    }

    return false;
}

void usb_poll(void)
{
    uint32_t i;

    for (i = 0; i < usb_xhci_controller_count; ++i)
    {
        if (!usb_xhci_initialized[i])
            continue;

        if (!xhci_select_controller(i))
            continue;

        xhci_poll();    // ⚡ polled at 1000 hz!
    }
}

/*
TODO
Add safe disconnect and shutdown handling
The required teardown order is:

Locate the MSC record associated with the disconnected slot.

Unregister the FAS device.

If FAS returns FAS_ERR_BUSY, preserve the record and slot; the device must not be freed while mounted.

Stop outstanding MSC transfers and clean up MSC-owned resources.

Disable or clean up configured xHCI endpoints as required by your controller implementation.

Release the xHCI slot.

Clear the record and make it available for reuse.

A teardown helper can begin like this:

static bool usb_msc_unregister_record(
    USB_MSC_Record *record
)
{
    FAS_Status status;

    if (record == NULL)
        return false;

    if (record->state == USB_MSC_RECORD_FREE)
        return true;

    if (record->state == USB_MSC_RECORD_REGISTERED)
    {
        status = fas_unregister_device(
            record->fas_device_id
        );

        if (status != FAS_OK)
        {
            // Keep the record, MSC context and slot alive.
            kprintf(
                "USB MSC: unregister blocked, status=%u\n",
                (unsigned)status
            );

            return false;
        }

        record->state = USB_MSC_RECORD_INITIALIZED;
    }

    // Continue with transfer quiescence, MSC teardown, endpoint cleanup, and slot release here. Only clear the record after every required cleanup step has succeeded.

    return true;
}
This is intentionally not a complete teardown function: the exact sequence for cancelling transfers and disabling endpoints depends on the xHCI cleanup APIs you have available. In particular, do not call xhci_release_slot() while DMA or transfer callbacks can still access resources owned by the slot.

Your current usb_shutdown() also needs to account for FAS registrations. Before shutting down an xHCI controller, unregister its MSC devices and quiesce their transfers. If a device is still mounted and cannot be unregistered, return failure and do not shut down the controller it depends on.

The current shutdown routine clears the public USB device table, but that alone does not unregister FAS devices or release the MSC records. Those are separate ownership responsibilities.
*/


bool usb_shutdown(void)
{
    uint32_t i;
    bool success;

    success = true;

    for (i = 0; i < usb_xhci_controller_count; ++i)
    {
        if (!usb_xhci_initialized[i])
            continue;

        if (!xhci_select_controller(i))
        {
            success = false;
            continue;
        }

        if (!xhci_shutdown())
        {
            kprintf(
                "USB: xHCI[%u] shutdown FAILED\n",
                i
            );
            success = false;
        }
        else
        {
            usb_xhci_initialized[i] = false;
        }
    }

    usb_clear_devices();

    return success;
}



// NOTE: Hot-Plugging not needed...
// static void usb_process_hub_changes(void)   // TODO 💩
// {
//     uint8_t bitmap[32];
//     uint16_t hub_slot_id;
//     uint16_t port_id;
//     uint16_t bitmap_length;
//     uint32_t byte_index;
//     uint8_t bit_mask;
//
//     for (hub_slot_id = 1u;
//          hub_slot_id <= XHCI_MAX_DEVICE_SLOTS;
//          ++hub_slot_id)
//     {
//         const XHCI_DEVICE *hub;
//
//         if (hub_slot_id > 255u)
//             break;
//
//         hub =
//             xhci_get_device(
//                 (uint8_t)hub_slot_id
//             );
//
//         if (hub == 0)
//             continue;
//
//         if (!hub->is_hub ||
//             !hub->configured)
//         {
//             continue;
//         }
//
//         bitmap_length =
//             (uint16_t)(
//                 ((uint32_t)hub->hub_port_count +
//                  1u + 7u) / 8u
//             );
//
//         if (bitmap_length == 0)
//             continue;
//
//         if (bitmap_length > sizeof(bitmap))
//             continue;
//
//         if (!xhci_hub_take_change_bitmap(
//             (uint8_t)hub_slot_id,
//             bitmap,
//             bitmap_length))
//         {
//             continue;
//         }
//
//         for (port_id = 1u;
//              port_id <= hub->hub_port_count;
//              ++port_id)
//         {
//             byte_index =
//                 (uint32_t)port_id / 8u;
//
//             bit_mask =
//                 (uint8_t)(
//                     1u <<
//                     (port_id % 8u)
//                 );
//
//             if ((bitmap[byte_index] &
//                 bit_mask) == 0)
//             {
//                 continue;
//             }
//
//             (void)usb_enumerate_hub_port(
//                 (uint8_t)hub_slot_id,
//                 (uint8_t)port_id
//             );
//         }
//     }
// }

//TODO BUG! HUB CODE is bricked!    NOTE: we do NOT need hot-plugging anyway...
// static uint32_t usb_hub_poll_counter;
// static uint8_t usb_hub_poll_passes;
//
// void usb_poll(void)
// {
//     xhci_poll();    // ⚡ polled at 1000 hz!
//
//     if (usb_hub_poll_passes >= 100u) // TEST only 100x; will be removed in the future.
//         return;
//
//     ++usb_hub_poll_counter;
//
//     if (usb_hub_poll_counter < 10u)   // 100 hz
//         return;
//
//     usb_hub_poll_counter = 0;
//      ++usb_hub_poll_passes;
//
//     usb_process_hub_changes();  // BUG this does not work! 💩 Keinen Bock mehr auf die Scheisse! xD
// }
