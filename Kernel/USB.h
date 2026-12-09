
// USB.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef USB_H
#define USB_H

#include <stdint.h>
#include <stdbool.h>

#define USB_SPEED_LOW                   1u
#define USB_SPEED_FULL                  2u
#define USB_SPEED_HIGH                  3u
#define USB_SPEED_SUPER                 4u

#define USB_DEVICE_CLASS_PER_INTERFACE  0x00u
#define USB_DEVICE_CLASS_HID            0x03u
#define USB_DEVICE_CLASS_MASS_STORAGE   0x08u
#define USB_DEVICE_CLASS_HUB            0x09u

#define USB_INTERFACE_CLASS_HID         0x03u

#define USB_HID_SUBCLASS_NONE           0x00u
#define USB_HID_SUBCLASS_BOOT           0x01u

#define USB_HID_PROTOCOL_NONE           0x00u
#define USB_HID_PROTOCOL_KEYBOARD       0x01u
#define USB_HID_PROTOCOL_MOUSE          0x02u

#define USB_MAX_DEVICES                 32u
#define USB_MAX_ENDPOINTS               16u
#define USB_MAX_INTERFACES              8u

typedef struct
{
    bool present;

    uint8_t address;
    uint8_t speed;

    uint8_t slot_id;

    uint16_t max_packet_size;

    uint16_t vendor_id;
    uint16_t product_id;

    uint8_t device_class;
    uint8_t device_subclass;
    uint8_t device_protocol;

    uint8_t configuration_value;

    uint8_t interface_number;

    uint8_t interface_class;
    uint8_t interface_subclass;
    uint8_t interface_protocol;

    uint8_t hid_type;

    uint8_t interrupt_in_endpoint;
    uint16_t interrupt_in_max_packet;

    uint8_t controller_index; // xHCI controller

} USB_DEVICE;

void usb_init(void);

uint32_t usb_get_device_count(void);

const USB_DEVICE *usb_get_device(
    uint32_t index
);

bool usb_keyboard_present(void);

bool usb_mouse_present(void);

void usb_poll(void);

bool usb_shutdown(void);

#endif

