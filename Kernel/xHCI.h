
// xHCI.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef XHCI_H
#define XHCI_H

#include <stdint.h>
#include <stdbool.h>

#include "PCI.h"
#include "DMA.h"

#define USB_MAX_XHCI_CONTROLLERS      4u     // seems to work on my Ryzen9 5900X, B550 AORUS PRO AC. two xHCI controller detected and initialized.

#define XHCI_MAX_DEVICE_SLOTS        16u
#define XHCI_MAX_HID_INTERFACES      16u
#define XHCI_MAX_HUB_PORTS           31u

#define XHCI_EVENT_QUEUE_SIZE        64u // TODO?
// NOTE: xhci_drain_events() correctly stops when xhci_collect_event() cannot push another event, but if the queue becomes
// full during initialization, the controller Event Ring cannot advance further until something consumes the queued events.

//BEGIN USB stuff
#define XHCI_PORT_SPEED_UNKNOWN         0u
#define XHCI_PORT_SPEED_FULL            1u
#define XHCI_PORT_SPEED_LOW             2u
#define XHCI_PORT_SPEED_HIGH            3u
#define XHCI_PORT_SPEED_SUPER           4u
#define XHCI_PORT_SPEED_SUPER_PLUS      5u

#define USB_REQUEST_SET_CONFIGURATION   0x09u

#define XHCI_BULK_MAX_TRB_LENGTH        65536u    // 🐢
//#define XHCI_BULK_MAX_TRB_LENGTH        131071u // TRB Transfer Length field is 17 bits. BUG?
//END USB stuff


typedef struct
{
    uint8_t modifiers;
    uint8_t reserved;

    uint8_t keys[6];
}
XHCI_HID_KEYBOARD_REPORT;


typedef struct
{
    uint8_t buttons;
    int8_t x;
    int8_t y;
    int8_t wheel;
}
XHCI_HID_MOUSE_REPORT;


// TODO XHCI_HID_GAMEPAD_REPORT


typedef enum
{
    XHCI_HID_DEVICE_NONE = 0,
    XHCI_HID_DEVICE_KEYBOARD,
    XHCI_HID_DEVICE_MOUSE
    //TODO XHCI_HID_DEVICE_GAMEPAD

} XHCI_HID_DEVICE_TYPE;


typedef struct
{
    uint8_t interface_number;
    uint8_t alternate_setting;

    uint8_t interface_class;
    uint8_t interface_subclass;
    uint8_t interface_protocol;

    uint8_t endpoint_count;

    uint8_t interrupt_in_endpoint;
    uint16_t interrupt_in_max_packet;
    uint8_t interrupt_in_interval;

    uint8_t interrupt_out_endpoint;
    uint16_t interrupt_out_max_packet;
    uint8_t interrupt_out_interval;

    XHCI_HID_DEVICE_TYPE type;

} XHCI_HID_INTERFACE;


typedef struct
{
    uint8_t port_id;
    uint8_t speed;

    uint32_t status;

    bool connected;
    bool enabled;
    bool resetting;

    bool connect_change;
    bool enable_change;
    bool reset_change;

} XHCI_PORT_STATE;


typedef struct
{
    uint16_t status;
    uint16_t change;

    bool connected;
    bool enabled;
    bool powered;
    bool resetting;

    uint8_t speed;

} XHCI_HUB_PORT_STATE;


typedef struct
{
    uint8_t type;
    uint8_t slot_id;
    uint8_t port_id;
    uint8_t completion_code;

    uint64_t parameter;
    uint32_t status;
    uint32_t control;

    uint8_t endpoint_id;
    uint32_t transfer_length;

} XHCI_EVENT;



typedef struct
{
    XHCI_EVENT events[XHCI_EVENT_QUEUE_SIZE];

    uint32_t read;
    uint32_t write;
    uint32_t count;

} XHCI_EVENT_QUEUE;


typedef struct
{
    uint8_t type;
    uint8_t slot_id;
    uint8_t endpoint_id;

    uint64_t parameter;

    bool match_type;
    bool match_slot_id;
    bool match_endpoint_id;
    bool match_parameter;

} XHCI_EVENT_MATCH;


typedef struct
{
    DMA_BUFFER dcbaa;
    DMA_BUFFER command_ring;
    DMA_BUFFER event_ring;
    DMA_BUFFER erst;
    DMA_BUFFER scratchpad_array;
    DMA_BUFFER scratchpad_buffers;

    uint32_t command_ring_enqueue;
    uint32_t event_ring_dequeue;

    uint8_t command_cycle;
    uint8_t event_cycle;

    uint32_t scratchpad_count;

    XHCI_EVENT_QUEUE event_queue;

    bool initialized;

    uint8_t enabled_slot;

    bool event_pending;


    // TODO: track command-ring consumer ownership before allowing multiple outstanding commands.
    uint32_t command_ring_dequeue;
    uint8_t command_dequeue_cycle;
    // TODO

} XHCI_DMA_STATE;


typedef struct
{
    bool present;
    bool configured;

    uint8_t interface_number;
    uint8_t alternate_setting;

    uint8_t endpoint_id;
    uint8_t endpoint_address;

    uint16_t max_packet_size;
    uint8_t interval;

    uint32_t transfer_ring_enqueue;
    uint8_t transfer_ring_cycle;

    DMA_BUFFER transfer_ring;
    DMA_BUFFER report_buffer;

    uint16_t report_buffer_length;
    uint16_t report_length;

    bool transfer_pending;

    XHCI_HID_DEVICE_TYPE type;
}
XHCI_HID_ENDPOINT;


typedef struct
{
    uint8_t  bLength;
    uint8_t  bDescriptorType;

    uint16_t wTotalLength;

    uint8_t  bNumInterfaces;
    uint8_t  bConfigurationValue;
    uint8_t  iConfiguration;

    uint8_t  bmAttributes;
    uint8_t  bMaxPower;

} XHCI_USB_CONFIGURATION_DESCRIPTOR;


typedef struct
{
    uint8_t interface_number;
    uint8_t alternate_setting;

    uint8_t interface_class;
    uint8_t interface_subclass;
    uint8_t interface_protocol;

    uint8_t endpoint_count;

    uint8_t interrupt_in_endpoint;
    uint16_t interrupt_in_max_packet;
    uint8_t interrupt_in_interval;

    uint8_t interrupt_out_endpoint;
    uint16_t interrupt_out_max_packet;
    uint8_t interrupt_out_interval;

    uint16_t report_descriptor_length;

    XHCI_HID_DEVICE_TYPE type;

} XHCI_HID_INTERFACE_INFO;      // TODO Do we still need this?


typedef struct
{
    XHCI_USB_CONFIGURATION_DESCRIPTOR descriptor;
    XHCI_HID_INTERFACE_INFO hid_interfaces[XHCI_MAX_HID_INTERFACES];
    uint8_t total_hid_interfaces;
} XHCI_HID_CONFIGURATION;


typedef struct
{
    bool present;
    bool configured;

    uint8_t interface_number;
    uint8_t alternate_setting;

    uint8_t endpoint_id;
    uint8_t endpoint_address;

    uint16_t max_packet_size;
    uint8_t interval;

    uint32_t transfer_ring_enqueue;
    uint8_t transfer_ring_cycle;

    DMA_BUFFER transfer_ring;
    DMA_BUFFER status_buffer;

    uint16_t status_length;
    uint16_t change_bitmap_length;
    bool transfer_pending;
    bool change_pending;

} XHCI_HUB_ENDPOINT;


typedef struct
{
    XHCI_USB_CONFIGURATION_DESCRIPTOR descriptor;

    uint8_t interface_number;
    uint8_t alternate_setting;
    uint8_t interface_protocol;  // bInterfaceProtocol

    uint8_t endpoint_address;
    uint16_t endpoint_max_packet;
    uint8_t endpoint_interval;

} XHCI_HUB_CONFIGURATION;


// NOTE: used for USB Stick FAS
typedef struct
{
    bool present;
    bool configured;
    bool transfer_pending;
    bool halted;

    uint8_t endpoint_address;
    uint8_t endpoint_id;
    uint16_t max_packet_size;

    uint32_t transfer_ring_enqueue;
    uint8_t transfer_ring_cycle;

    DMA_BUFFER transfer_ring;

    uint64_t pending_trb_physical;
    uint32_t pending_length;
    uint32_t actual_length;
    uint8_t completion_code;
} XHCI_BULK_ENDPOINT;


typedef struct
{
    bool allocated;
    bool addressed;
    bool configured;
    bool is_hub;

    uint8_t slot_id;
    uint8_t address;

    uint8_t port_id;
    uint8_t root_port_id;
    uint8_t speed;

    uint8_t parent_slot_id;
    uint8_t parent_port_id;
    uint8_t topology_depth;

    uint8_t tt_hub_slot_id;
    uint8_t tt_port_id;
    uint8_t tt_think_time;
    bool tt_valid;

    uint32_t route_string;

    uint8_t hub_port_count;
    uint8_t hub_configuration_value;
    uint16_t hub_characteristics;
    uint8_t hub_power_on_delay;
    uint8_t hub_tt_think_time;
    uint8_t hub_interface_number;
    bool hub_multi_tt;

    uint8_t child_slot_id[XHCI_MAX_HUB_PORTS];

    XHCI_HUB_ENDPOINT hub_endpoint;

    XHCI_HUB_CONFIGURATION hub_configuration_info;

    DMA_BUFFER device_context;
    DMA_BUFFER input_context;
    DMA_BUFFER ep0_ring;
    DMA_BUFFER descriptor_buffer;

    uint32_t ep0_ring_enqueue;
    uint8_t ep0_ring_cycle;

    uint16_t vendor_id;
    uint16_t product_id;

    uint16_t usb_version;
    uint16_t device_version;

    uint8_t device_class;
    uint8_t device_subclass;
    uint8_t device_protocol;

    uint16_t max_packet_size0;

    uint8_t manufacturer_string;
    uint8_t product_string;
    uint8_t serial_string;

    uint8_t configuration_count;

    XHCI_HID_INTERFACE hid_interfaces[XHCI_MAX_HID_INTERFACES];

    XHCI_HID_ENDPOINT hid_endpoints[XHCI_MAX_HID_INTERFACES];

    uint8_t hid_interface_count;

    uint8_t configuration_value;

    XHCI_USB_CONFIGURATION_DESCRIPTOR hid_configuration;

    XHCI_HID_CONFIGURATION hid_configuration_info;

    XHCI_BULK_ENDPOINT bulk_in;
    XHCI_BULK_ENDPOINT bulk_out;

} XHCI_DEVICE;


typedef struct
{
    uint8_t  bLength;
    uint8_t  bDescriptorType;
    uint16_t bcdUSB;

    uint8_t  bDeviceClass;
    uint8_t  bDeviceSubClass;
    uint8_t  bDeviceProtocol;

    uint8_t  bMaxPacketSize0;

    uint16_t idVendor;
    uint16_t idProduct;
    uint16_t bcdDevice;

    uint8_t  iManufacturer;
    uint8_t  iProduct;
    uint8_t  iSerialNumber;

    uint8_t  bNumConfigurations;

} XHCI_USB_DEVICE_DESCRIPTOR;


typedef struct
{
    uint16_t vendor_id;
    uint16_t product_id;

    uint16_t usb_version;
    uint16_t device_version;

    uint8_t device_class;
    uint8_t device_subclass;
    uint8_t device_protocol;

    uint16_t max_packet_size0;

    uint8_t manufacturer_string;
    uint8_t product_string;
    uint8_t serial_string;

    uint8_t configuration_count;

} XHCI_DEVICE_IDENTITY;


typedef struct
{
    uint8_t bLength;
    uint8_t bDescriptorType;

    uint8_t bInterfaceNumber;
    uint8_t bAlternateSetting;
    uint8_t bNumEndpoints;

    uint8_t bInterfaceClass;
    uint8_t bInterfaceSubClass;
    uint8_t bInterfaceProtocol;

    uint8_t iInterface;

} XHCI_USB_INTERFACE_DESCRIPTOR;


typedef struct
{
    uint8_t  bLength;
    uint8_t  bDescriptorType;

    uint8_t  bEndpointAddress;
    uint8_t  bmAttributes;

    uint16_t wMaxPacketSize;

    uint8_t  bInterval;

} XHCI_USB_ENDPOINT_DESCRIPTOR;


typedef struct
{
    XHCI_USB_CONFIGURATION_DESCRIPTOR descriptor;

    uint16_t total_length;

    uint8_t interface_count;

    uint8_t hid_interface_count;

    XHCI_HID_INTERFACE_INFO hid_interfaces[XHCI_MAX_HID_INTERFACES];

} XHCI_CONFIGURATION_INFO;


typedef struct
{
    const PCI_DEVICE *pci;

    volatile uint8_t *mmio;
    uint32_t mmio_size;
    PCI_MMIO_UNMAP unmap;

    uint8_t cap_length;
    uint16_t hci_version;

    uint32_t hcs_params2;
    uint32_t hcc_params;

    uint32_t dboff;
    uint32_t rtsoff;

    uint32_t page_size;

    uint32_t context_size;

    uint8_t max_ports;

    uint8_t max_slots;

    uint16_t max_interrupters;

    uint32_t max_scratchpads;

    XHCI_DMA_STATE dma;

    uint8_t enabled_slot;

    XHCI_DEVICE devices[XHCI_MAX_DEVICE_SLOTS];

    bool running;

    bool address_timeout;
    bool transfer_timeout;

    uint8_t port_protocol[256]; //NEW The index is the actual xHCI root-port ID. Values will be: - 0: unknown - 2: USB 2 - 3: USB 3     // BUG  256?

} XHCI_CONTROLLER;
// TODO make it smaller (memory footprint);

bool xhci_init(
    const PCI_DEVICE *pci,
    PCI_MMIO_MAP map,
    PCI_MMIO_UNMAP unmap
);

//void xhci_shutdown(void);
bool xhci_shutdown(void);

// Public stuff
bool xhci_get_port(
    uint8_t port_id,
    XHCI_PORT_STATE *state
);

bool xhci_poll_event(
    XHCI_EVENT *event
);

bool xhci_enable_slot(
    uint8_t *slot_id
);

bool xhci_disable_slot(
    uint8_t slot_id
);

bool xhci_release_slot(
    uint8_t slot_id
);

// root-port convenience wrapper
bool xhci_address_device(
    uint8_t slot_id,
    uint8_t port_id,
    uint8_t speed
);

bool xhci_get_device_descriptor(
    uint8_t slot_id,
    uint8_t *descriptor,
    uint8_t length
);

bool xhci_get_configuration_descriptor(
    uint8_t slot_id,
    uint8_t configuration_index,
    uint8_t *configuration,
    uint16_t length
);

bool xhci_initialize_hid(
    uint8_t slot_id
);

bool xhci_configure_hid_device(
XHCI_DEVICE *device
);

// xHCI device accessor
XHCI_DEVICE *xhci_get_device(
    uint8_t slot_id
);

bool xhci_configure_device(
    uint8_t slot_id
);

bool xhci_get_port_state(
    uint8_t port_id,
    XHCI_PORT_STATE *port
);

uint8_t xhci_get_port_count(void);

void xhci_poll(void);

bool xhci_reset_port(
    uint8_t port_id
);

// public prototypes
bool xhci_address_device_path(
    uint8_t slot_id,
    uint8_t root_port_id,
    uint8_t parent_slot_id,
    uint8_t parent_port_id,
    uint8_t speed
);

bool xhci_configure_hub(
    uint8_t slot_id
);

bool xhci_hub_get_port_state(
    uint8_t hub_slot_id,
    uint8_t port_id,
    XHCI_HUB_PORT_STATE *state
);

bool xhci_hub_reset_port(
    uint8_t hub_slot_id,
    uint8_t port_id,
    const XHCI_HUB_PORT_STATE *initial_state
);

// public HACK prototypes
bool xhci_address_device_timed_out(void);
bool xhci_transfer_timed_out(void);

// public bitmap API
bool xhci_hub_take_change_bitmap(
    uint8_t hub_slot_id,
    uint8_t *bitmap,
    uint16_t bitmap_length
);

//HACK to power Hubs
bool xhci_hub_power_port(
    uint8_t hub_slot_id,
    uint8_t port_id
);

// controller states
bool xhci_select_controller(uint32_t index);
uint32_t xhci_get_active_controller(void);

// NOTE: used for USB Stick FAS
bool xhci_bulk_transfer(
    uint32_t controller_index,
    uint8_t slot_id,
    uint8_t endpoint_address,
    void *buffer,
    uint32_t length,
    uint32_t *actual_length,
    uint32_t timeout_ms
);

bool xhci_configure_bulk_endpoint(
    uint32_t controller_index,
    uint8_t slot_id,
    uint8_t endpoint_address,
    uint16_t max_packet_size
);

// helper used in USB.c for USB_MSC
uint16_t xhci_usb_le16(const uint8_t *data);

bool xhci_submit_hid_control_request(
    XHCI_DEVICE *device,
    uint8_t request_type,
    uint8_t request,
    uint16_t value,
    uint16_t index,
    uint64_t *status_trb_address
);

bool xhci_wait_hid_control_request(
    XHCI_DEVICE *device,
    uint64_t status_trb_address
);

bool xhci_submit_set_interface(
    XHCI_DEVICE *device,
    uint8_t interface_number,
    uint8_t alternate_setting
);

void xhci_zero(void *address, uint32_t size);

#endif
