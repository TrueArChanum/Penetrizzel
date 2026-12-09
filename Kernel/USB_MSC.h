
// USB_MSC.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef USB_MSC_H
#define USB_MSC_H

#include <stdint.h>
#include <stdbool.h>

#include "FAS_32.h"
#include "USB.h"


#define USB_MSC_MAX_TRANSFER_SECTORS    128u // (64 KiB) per READ(10), provided the xHCI bulk-transfer implementation safely supports a 64 KiB data buffer and handles its TRB/DMA constraints correctly.

#define USB_MSC_CLASS                   0x08u
#define USB_MSC_SUBCLASS_SCSI           0x06u
#define USB_MSC_PROTOCOL_BOT            0x50u

typedef enum {

    USB_MSC_OK = 0,
    USB_MSC_ERR_INVALID,
    USB_MSC_ERR_IO,
    USB_MSC_ERR_NOT_READY,
    USB_MSC_ERR_UNSUPPORTED,
    USB_MSC_ERR_SCSI

} USB_MSC_Status;

/*
 * The transport callback must perform a synchronous bulk transfer and
 * report the actual number of bytes transferred. It must return false
 * on transfer failure, timeout, or unrecovered endpoint error.
 *
 * endpoint_address is the USB endpoint descriptor address; bit 7
 * indicates IN. The buffer must be DMA-accessible, and its address
 * must be valid for the xHCI controller.
 *
 * Both bulk-IN and bulk-OUT endpoints must be configured before
 * initializing the MSC transport.
 */

/*
TODO issue: BOT recovery
When xhci_bulk_transfer() reports an error, your code marks the endpoint as halted:

endpoint->halted = true;
But your USB MSC layer has no corresponding BOT recovery path that resets the transport and recovers the affected endpoint after a failed command.

That can leave subsequent commands failing even after the original issue disappears.
A proper recovery implementation should handle the Bulk-Only Mass Storage Reset request,
clear the appropriate endpoint halt conditions, and restore the xHCI endpoint state correctly.
Simply setting halted = false is unsafe.
*/

typedef bool (*USB_MSC_BulkTransfer)(
    void *context,
    uint8_t endpoint_address,
    void *buffer,
    uint32_t length,
    uint32_t *actual_length
);

typedef struct {
    const USB_DEVICE *device;
    void *transport_context;
    USB_MSC_BulkTransfer bulk_transfer;

    uint8_t bulk_in_endpoint;
    uint8_t bulk_out_endpoint;
    uint8_t interface_number;

    uint16_t bulk_in_max_packet;
    uint16_t bulk_out_max_packet;

    uint32_t tag;
    uint32_t sector_size;
    uint64_t sector_count;

    bool initialized;
    bool writable;
    bool synchronize_cache_unsupported;

} USB_MSC;

USB_MSC_Status usb_msc_init(
    USB_MSC *msc,
    const USB_DEVICE *device,
    uint8_t interface_number,
    uint8_t bulk_in_endpoint,
    uint16_t bulk_in_max_packet,
    uint8_t bulk_out_endpoint,
    uint16_t bulk_out_max_packet,
    USB_MSC_BulkTransfer transfer,
    void *transport_context
);

FAS_Status usb_msc_register_fas(
    USB_MSC *msc,
    uint32_t *fas_device_id
);

FAS_Status usb_msc_read_sectors(
    void *context,
    uint64_t lba,
    uint32_t count,
    void *buffer
);

FAS_Status usb_msc_write_sectors(
    void *context,
    uint64_t lba,
    uint32_t count,
    const void *buffer
);

FAS_Status usb_msc_flush(void *context);

#endif
