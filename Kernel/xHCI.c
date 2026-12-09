
// xHCI.c                       Extensible Host Controller Interface AKA "Nightmare Fuel" 🫩

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

/*
TODO / new TEST
ADDR_TIMEOUT_ like 5000 instead of 666?
*/


#include "xHCI.h"
#include "keyboard.h"
#include "kprintf.h"
#include "mouse.h"
#include "pit.h"
#include <string.h>

// TRB stuff (Transfer Request Blocks)
#define XHCI_TRB_SIZE                  16u
#define XHCI_COMMAND_RING_TRBS         256u
#define XHCI_EVENT_RING_TRBS           256u
#define XHCI_EVENT_RING_SEGMENTS       1u
#define XHCI_ERST_ENTRY_SIZE           16u
#define XHCI_CONTEXT_SIZE_32           32u
#define XHCI_CONTEXT_SIZE_64           64u

#define XHCI_PRIMARY_INTERRUPTER       0u

#define XHCI_PORTSC_CCS       (1u << 0)
#define XHCI_PORTSC_PED       (1u << 1)
#define XHCI_PORTSC_OCA       (1u << 3)
#define XHCI_PORTSC_PR        (1u << 4)

#define XHCI_PORTSC_PLS_SHIFT 5u
#define XHCI_PORTSC_PLS_MASK  (0xFu << XHCI_PORTSC_PLS_SHIFT)

#define XHCI_PORTSC_PP        (1u << 9)

#define XHCI_PORTSC_SPEED_SHIFT 10u
#define XHCI_PORTSC_SPEED_MASK \
(0xFu << XHCI_PORTSC_SPEED_SHIFT)

#define XHCI_PORTSC_PIC_MASK  (3u << 14)

#define XHCI_PORTSC_LWS       (1u << 16)

#define XHCI_PORTSC_CSC       (1u << 17)
#define XHCI_PORTSC_PEC       (1u << 18)
#define XHCI_PORTSC_WRC       (1u << 19)
#define XHCI_PORTSC_OCC       (1u << 20)
#define XHCI_PORTSC_PRC       (1u << 21)
#define XHCI_PORTSC_PLC       (1u << 22)
#define XHCI_PORTSC_CEC       (1u << 23)

#define XHCI_PORTSC_CAS       (1u << 24)

#define XHCI_PORTSC_WCE       (1u << 25)
#define XHCI_PORTSC_WDE       (1u << 26)
#define XHCI_PORTSC_WOE       (1u << 27)

#define XHCI_PORTSC_WPR       (1u << 31)

#define XHCI_PORTSC_BASE                 0x400u
#define XHCI_PORTSC_STRIDE               0x10u

#define XHCI_PORTSC_CHANGE_MASK      \
(XHCI_PORTSC_CSC |                   \
XHCI_PORTSC_PEC |                    \
XHCI_PORTSC_WRC |                    \
XHCI_PORTSC_OCC |                    \
XHCI_PORTSC_PRC |                    \
XHCI_PORTSC_PLC |                    \
XHCI_PORTSC_CEC)

#define XHCI_PORTSC_RW_MASK \
(XHCI_PORTSC_PLS_MASK | \
XHCI_PORTSC_PP | \
XHCI_PORTSC_PIC_MASK | \
XHCI_PORTSC_WCE | \
XHCI_PORTSC_WDE | \
XHCI_PORTSC_WOE)

#define XHCI_PORTSC_RW1C_MASK \
(XHCI_PORTSC_PED | \
XHCI_PORTSC_CSC | \
XHCI_PORTSC_PEC | \
XHCI_PORTSC_WRC | \
XHCI_PORTSC_OCC | \
XHCI_PORTSC_PRC | \
XHCI_PORTSC_PLC | \
XHCI_PORTSC_CEC)

#define XHCI_PORTSC_PR (1u << 4)

#define XHCI_TRB_TYPE_COMMAND_COMPLETION  33u
#define XHCI_TRB_TYPE_PORT_STATUS_CHANGE  34u
#define XHCI_TRB_TYPE_TRANSFER_EVENT      32u

#define XHCI_TRB_TYPE_ENABLE_SLOT         9u
#define XHCI_TRB_TYPE_DISABLE_SLOT       10u

#define XHCI_COMPLETION_SUCCESS           1u
#define XHCI_COMPLETION_NO_SLOTS          9u

#define XHCI_EVENT_TYPE_MASK              0x0000FC00u
#define XHCI_EVENT_TYPE_SHIFT             10u

#define XHCI_EVENT_SLOT_ID_SHIFT          24u
#define XHCI_EVENT_SLOT_ID_MASK           0xFF000000u

#define XHCI_EVENT_PORT_ID_SHIFT          24u
#define XHCI_EVENT_PORT_ID_MASK           0xFF000000u

#define XHCI_TRB_TYPE_ADDRESS_DEVICE        11u

#define XHCI_TRB_TYPE_SETUP_STAGE           2u
#define XHCI_TRB_TYPE_DATA_STAGE            3u
#define XHCI_TRB_TYPE_STATUS_STAGE          4u

#define XHCI_TRB_CHAIN                      0x00000010u

#define XHCI_EP_TYPE_CONTROL_BIDIRECTIONAL  4u

#define XHCI_INPUT_CONTROL_ADD_SLOT         0x00000001u
#define XHCI_INPUT_CONTROL_ADD_EP0          0x00000002u

#define XHCI_TRB_TYPE_LINK                6u
#define XHCI_TRB_TYPE_EVALUATE_CONTEXT   13u

#define XHCI_EVALUATE_CONTEXT_SLOT_SHIFT 24u

#define XHCI_SLOT_CONTEXT_ROUTE_STRING_MASK 0x000FFFFFu

#define XHCI_SLOT_CONTEXT_SPEED_SHIFT       20u
#define XHCI_SLOT_CONTEXT_SPEED_MASK        0x00F00000u

#define XHCI_SLOT_CONTEXT_MTT_SHIFT 25u
#define XHCI_SLOT_CONTEXT_MTT       0x02000000u

#define XHCI_SLOT_CONTEXT_CONTEXT_ENTRIES_SHIFT 27u
#define XHCI_SLOT_CONTEXT_CONTEXT_ENTRIES_MASK  0xF8000000u


#define XHCI_SLOT_CONTEXT_ROOT_HUB_PORT_SHIFT 16u
#define XHCI_SLOT_CONTEXT_ROOT_HUB_PORT_MASK  0x00FF0000u

/*
 * xHCI Endpoint Context layout:
 * DWORD 0:
 *    bits  0:2   Endpoint State
 *    bits  3:7   reserved / endpoint state-related fields
 *    bits  8:15  Interval / related fields
 *
 * DWORD 1:
 *    bit   0     Force Event
 *    bits  1:2   CErr
 *    bits  3:5   EP Type
 *    bit   6     reserved
 *    bit   7     HID
 *    bits  8:15  Max Burst Size
 *    bits 16:31  Max Packet Size
 *
 * DWORD 2-3:
 *    TR Dequeue Pointer + DCS
 *
 * DWORD 4:
 *    Average TRB Length
 *    Max ESIT Payload
 */

#define XHCI_EP_CONTEXT_CERR_SHIFT          1u
#define XHCI_EP_CONTEXT_CERR_MASK           0x00000006u

#define XHCI_EP_CONTEXT_TYPE_SHIFT          3u
#define XHCI_EP_CONTEXT_TYPE_MASK           0x00000038u

#define XHCI_EP_CONTEXT_MAX_BURST_MASK      0x0000FF00u

#define XHCI_EP_CONTEXT_MAX_PACKET_SHIFT    16u


#define XHCI_DEVICE_CONTEXT_CONTEXTS       32u
#define XHCI_INPUT_CONTEXT_CONTEXTS        33u
#define XHCI_MAX_ENDPOINT_ID 31u

#define XHCI_ADDRESS_DEVICE_BSR             0x00000200u

#define XHCI_ADDRESS_DEVICE_SLOT_SHIFT      24u
#define XHCI_ADDRESS_DEVICE_SLOT_MASK       0xFF000000u

#define XHCI_EP_CONTEXT_AVG_TRB_SHIFT       0u
#define XHCI_EP_CONTEXT_AVG_TRB_MASK        0x0000FFFFu

#define XHCI_EP0_RING_TRBS                  32u

#define XHCI_ADDRESS_DEVICE_TIMEOUT         XHCI_TIMEOUT

#define XHCI_USB_CLASS_HID                 0x03u

#define XHCI_USB_HID_SUBCLASS_NONE         0x00u
#define XHCI_USB_HID_SUBCLASS_BOOT         0x01u

#define XHCI_USB_HID_PROTOCOL_NONE         0x00u
#define XHCI_USB_HID_PROTOCOL_KEYBOARD     0x01u
#define XHCI_USB_HID_PROTOCOL_MOUSE        0x02u

#define XHCI_CAP_CAPLENGTH            0x00u
#define XHCI_CAP_HCIVERSION           0x02u
#define XHCI_CAP_HCSPARAMS1           0x04u
#define XHCI_CAP_HCSPARAMS2           0x08u
#define XHCI_CAP_HCCPARAMS1           0x10u
#define XHCI_CAP_DBOFF                0x14u
#define XHCI_CAP_RTSOFF               0x18u

#define XHCI_OP_USBCMD                0x00u
#define XHCI_OP_USBSTS                0x04u
#define XHCI_OP_PAGESIZE              0x08u

// Command Ring Control Register
#define XHCI_OP_CRCR                 0x18u
#define XHCI_OP_DCBAAP               0x30u
#define XHCI_OP_CONFIG               0x38u

#define XHCI_USBCMD_RUN              0x00000001u
#define XHCI_USBCMD_HCRST            0x00000002u
#define XHCI_USBCMD_INTE             0x00000004u

#define XHCI_USBSTS_HCH              0x00000001u
#define XHCI_USBSTS_CNR              0x00000800u
#define XHCI_USBSTS_HCE              0x00001000u

#define XHCI_HCSPARAMS1_MAX_SLOTS_MASK       0x000000FFu
#define XHCI_HCSPARAMS1_MAX_INTR_SHIFT       8u
#define XHCI_HCSPARAMS1_MAX_INTR_MASK        0x000007FFu
#define XHCI_HCSPARAMS1_MAX_PORTS_SHIFT      24u
#define XHCI_HCSPARAMS1_MAX_PORTS_MASK       0x000000FFu

#define XHCI_HCSPARAMS2_SCRATCHPAD_HI_SHIFT  21u
#define XHCI_HCSPARAMS2_SCRATCHPAD_HI_MASK   0x03E00000u

#define XHCI_HCSPARAMS2_SCRATCHPAD_LO_SHIFT  27u
#define XHCI_HCSPARAMS2_SCRATCHPAD_LO_MASK   0xF8000000u

#define XHCI_HCCPARAMS1_AC64            0x00000001u

#define XHCI_HCCPARAMS1_CSZ             0x00000004u

#define XHCI_PAGESIZE_MASK              0x0000FFFFu

#define XHCI_CRCR_RCS                   0x00000001ull
#define XHCI_CRCR_PTR_MASK              0xFFFFFFFFFFFFFFC0ull

#define XHCI_CONFIG_MAX_SLOTS_MASK      0x000000FFu

#define XHCI_RUNTIME_MFINDEX            0x00u
#define XHCI_RUNTIME_INTERRUPTER_BASE   0x20u
#define XHCI_RUNTIME_INTERRUPTER_SIZE   0x20u

#define XHCI_INTR_IMAN                  0x00u
#define XHCI_INTR_IMOD                  0x04u
#define XHCI_INTR_ERSTSZ                0x08u
#define XHCI_INTR_ERSTBA                0x10u
#define XHCI_INTR_ERDP                  0x18u

#define XHCI_IMAN_IP                    0x00000001u
#define XHCI_IMAN_IE                    0x00000002u

#define XHCI_ERDP_EHB                   0x00000008ull
#define XHCI_ERDP_PTR_MASK              0xFFFFFFFFFFFFFFF0ull

#define XHCI_TRB_CYCLE                  0x00000001u

//NOTE: info: BIOS releases ownership after 5 to 25 ms (random TESTs); just to get the magnitude.

#define XHCI_TIMEOUT                           666u
#define XHCI_PORT_RESET_TIMEOUT_LOOPS          666u
#define XHCI_PORT_RESET_DELAY_LOOPS            10u

#define XHCI_OWNERSHIP_TIMEOUT_MS 1000u

#define XHCI_HID_TRANSFER_RING_TRBS       32u
#define XHCI_HID_REPORT_BUFFER_SIZE       512u

#define XHCI_EP_CONTEXT_TYPE_INTERRUPT_IN 7u

#define XHCI_EP_CONTEXT_ERROR_COUNT_SHIFT 1u
#define XHCI_EP_CONTEXT_INTERVAL_SHIFT    16u
#define XHCI_EP_CONTEXT_INTERVAL_MASK     0x00FF0000u

#define XHCI_EP_CONTEXT_MAX_BURST_SHIFT   8u
#define XHCI_EP_CONTEXT_MAX_PACKET_SHIFT  16u
#define XHCI_EP_CONTEXT_MAX_PACKET_MASK   0xFFFF0000u

#define XHCI_EP_CONTEXT_DEQUEUE_DCS       0x1ull

#define XHCI_TRB_TYPE_NORMAL              1u
#define XHCI_TRB_NORMAL_IOC               (1u << 5)
#define XHCI_TRB_NORMAL_ISP               (1u << 2)

#define XHCI_TRANSFER_EVENT_ED            (1u << 2)

#define XHCI_TRB_TYPE_PORT_STATUS_CHANGE_EVENT 0x22u

/*
USB endpoint address     DCI
--------------------     ---
0x01  EP1 OUT             2
0x81  EP1 IN              3
0x02  EP2 OUT             4
0x82  EP2 IN              5
...
0x0F  EP15 OUT           30
0x8F  EP15 IN            31
*/
#define XHCI_EP_ID_FROM_ADDRESS(address) \
((uint8_t)((((address) & 0x0Fu) << 1) | \
(((address) & 0x80u) != 0 ? 1u : 0u)))

/*
 * Command TRB types.
 *
 * xHCI Configure Endpoint Command = TRB Type 12.
 */
#ifndef XHCI_TRB_TYPE_CONFIGURE_ENDPOINT
#define XHCI_TRB_TYPE_CONFIGURE_ENDPOINT  12u
#endif

/*
 * Transfer Event Completion Codes.
 *
 * xHCI Short Packet = Completion Code 13.
 */

#define XHCI_COMPLETION_SHORT_PACKET      13u

#define XHCI_TRB_IOC          0x00000020u
#define XHCI_TRB_LINK_TC      0x00000002u
#define XHCI_TRB_TYPE_SHIFT   10u

// xHCI extended capability parsing
#define XHCI_HCCPARAMS1_XECP_SHIFT       16u
#define XHCI_HCCPARAMS1_XECP_MASK        0xFFFF0000u

#define XHCI_EXT_CAP_ID_MASK             0x000000FFu
#define XHCI_EXT_CAP_NEXT_MASK           0x0000FF00u
#define XHCI_EXT_CAP_NEXT_SHIFT          8u

#define XHCI_EXT_CAP_LEGACY_SUPPORT      1u

#define XHCI_LEGACY_BIOS_OWNED           0x00010000u
#define XHCI_LEGACY_OS_OWNED             0x01000000u

#define XHCI_LEGACY_CTLSTS_OFFSET        0x04u

#define XHCI_HCCPARAMS1_PPC (1u << 3)
#define XHCI_PORT_POWER_DELAY_LOOPS 25u


#define XHCI_LEGACY_DISABLE_SMI ((0x7u << 1) | (0xFFu << 5) | (0x7u << 17))
#define XHCI_LEGACY_SMI_EVENTS (0x7u << 29)


// USB HUB stuff
#define XHCI_SLOT_CONTEXT_HUB                   0x04000000u

#define XHCI_SLOT_CONTEXT_PARENT_HUB_SLOT_SHIFT 0u
#define XHCI_SLOT_CONTEXT_PARENT_HUB_SLOT_MASK  0x000000FFu

#define XHCI_SLOT_CONTEXT_PARENT_PORT_SHIFT     8u
#define XHCI_SLOT_CONTEXT_PARENT_PORT_MASK      0x0000FF00u

#define XHCI_SLOT_CONTEXT_TT_HUB_SLOT_SHIFT 0u
#define XHCI_SLOT_CONTEXT_TT_HUB_SLOT_MASK  0x000000FFu

#define XHCI_SLOT_CONTEXT_TT_PORT_SHIFT     8u
#define XHCI_SLOT_CONTEXT_TT_PORT_MASK      0x0000FF00u

#define XHCI_SLOT_CONTEXT_TT_THINK_TIME_SHIFT 16u
#define XHCI_SLOT_CONTEXT_TT_THINK_TIME_MASK  0x00030000u

#define USB_REQUEST_SET_INTERFACE           0x0Bu
#define USB_REQUEST_TYPE_STANDARD_INTERFACE 0x01u

#define USB_HUB_TTTT_SHIFT                  5u
#define USB_HUB_TTTT_MASK                   0x00000060u

#define XHCI_HUB_INITIAL_PORT_COUNT 4u



#define XHCI_SLOT_CONTEXT_NUMBER_OF_PORTS_SHIFT 24u
#define XHCI_SLOT_CONTEXT_NUMBER_OF_PORTS_MASK  0xFF000000u

#define USB_REQUEST_GET_STATUS                 0x00u
#define USB_REQUEST_SET_FEATURE                0x03u
#define USB_REQUEST_CLEAR_FEATURE              0x01u

#define USB_REQUEST_TYPE_HUB_GET_STATUS        0xA3u
#define USB_REQUEST_TYPE_HUB_SET_FEATURE       0x23u
#define USB_REQUEST_TYPE_HUB_CLEAR_FEATURE     0x23u

#define USB_DESCRIPTOR_TYPE_CONFIGURATION  0x02u
#define USB_DESCRIPTOR_TYPE_INTERFACE      0x04u
#define USB_DESCRIPTOR_TYPE_ENDPOINT       0x05u
#define USB_DESCRIPTOR_TYPE_HUB            0x29u

#define USB_HUB_PORT_CONNECTION                0x0001u
#define USB_HUB_PORT_ENABLE                    0x0002u
#define USB_HUB_PORT_RESET                     0x0010u
#define USB_HUB_PORT_POWER                     0x0100u
#define USB_HUB_PORT_LOW_SPEED                 0x0200u
#define USB_HUB_PORT_HIGH_SPEED                0x0400u

//NEW stuff
#define XHCI_EXT_CAP_SUPPORTED_PROTOCOL 2u
#define XHCI_PORT_PROTOCOL_UNKNOWN 0u
#define XHCI_PORT_PROTOCOL_USB2 2u
#define XHCI_PORT_PROTOCOL_USB3 3u

// SuperSpeed hub status definitions
/*
TODO another missing SuperSpeed requirement.

Your current code has no SET_HUB_DEPTH request.

SuperSpeed hubs use the USB Route String to route traffic to downstream devices. Each hub must know its depth in the topology. The USB 3.2 specification explicitly describes setting the hub depth as part of hub configuration.
e2e.ti.com


The request is:
Field	Value
bmRequestType	0x20
bRequest	0x0C
wValue	Hub depth
wIndex	0
wLength	0

You already track:
device->topology_depth


in XHCI_DEVICE. That gives us the value to use for the hub's depth, subject to the USB-defined maximum of 4.

The request should be sent after SET_CONFIGURATION, before enumerating any downstream devices.
*/

#define USB_SS_HUB_PORT_LINK_STATE_SHIFT       5u
#define USB_SS_HUB_PORT_LINK_STATE_MASK        (0x0Fu << 5)

#define USB_SS_HUB_PORT_POWER                  (1u << 9)
#define USB_SS_HUB_PORT_SPEED_SHIFT            10u
#define USB_SS_HUB_PORT_SPEED_MASK             (0x07u << 10)

#define USB_SS_HUB_PORT_C_BH_RESET             (1u << 5)
#define USB_SS_HUB_PORT_C_LINK_STATE           (1u << 6)
#define USB_SS_HUB_PORT_C_CONFIG_ERROR         (1u << 7)

#define USB_HUB_FEATURE_BH_PORT_RESET          28u
#define USB_HUB_FEATURE_C_BH_PORT_RESET        29u


#define USB_HUB_FEATURE_PORT_RESET             4u
#define USB_HUB_FEATURE_PORT_POWER             8u
#define USB_HUB_FEATURE_C_PORT_RESET           20u

#define XHCI_HUB_PORT_RESET_TIMEOUT            1000u

// NOTE: used for USB Stick FAS
#define XHCI_EP_CONTEXT_TYPE_BULK_OUT 2u
#define XHCI_EP_CONTEXT_TYPE_BULK_IN  6u

#define XHCI_BULK_TRANSFER_RING_TRBS  32u


//BEGIN four controller states
static XHCI_CONTROLLER xhci_controllers[USB_MAX_XHCI_CONTROLLERS];
static uint32_t xhci_active_controller;
#define xhci_controller (xhci_controllers[xhci_active_controller])
//END four controller states


//BEGIN TIMEOUT stuff
// NOTE: #define PIT_TICK_DIVISOR      1193u
//       #define PIT_BASE_FREQUENCY 1193182u
// WARNING: do NOT measure exactly one full PIT period! "Elapsed calculation" is a modulo counter calculation.
// The PIT counter period, the interrupt frequency, the USB polling frequency and the FPS frequency are effectively coupled together.
// Must stay below PIT_TICK_DIVISOR: a full-period interval can wrap back to the same counter value, making pit_elapsed() incorrectly report 0.
#define XHCI_PIT_CLOCKS_PER_MS 1000u    // ~0.84 ms, not 1 ms. Whateva...

static void xhci_delay_1ms(void)
{
    uint16_t start;
    uint16_t now;

    start = pit_read_counter();

    for (;;)
    {
        now = pit_read_counter();

        if (pit_elapsed(start, now) >= XHCI_PIT_CLOCKS_PER_MS)
            return;
    }
}
//END TIMEOUT stuff

static bool xhci_range_valid(
    uint32_t offset,
    uint32_t size
)
{
    uint32_t end;

    if (xhci_controller.mmio == 0)
        return false;

    if (size == 0)
        return false;

    end = offset + size;

    if (end < offset)
        return false;

    if (end > xhci_controller.mmio_size)
        return false;

    return true;
}

static bool xhci_read32_checked(
    uint32_t offset,
    uint32_t *value
)
{
    volatile uint32_t *reg;

    if (value == 0)
        return false;

    if (!xhci_range_valid(
        offset,
        sizeof(uint32_t)))
    {
        return false;
    }

    reg = (volatile uint32_t *)(
        xhci_controller.mmio + offset
    );

    *value = *reg;

    return true;
}

static bool xhci_read8_checked(
    uint32_t offset,
    uint8_t *value
)
{
    volatile uint8_t *reg;

    if (value == 0)
        return false;

    if (!xhci_range_valid(offset, sizeof(uint8_t)))
        return false;

    reg = (volatile uint8_t *)(xhci_controller.mmio + offset);
    *value = *reg;
    return true;
}

static bool xhci_write8_checked(
    uint32_t offset,
    uint8_t value
)
{
    volatile uint8_t *reg;

    if (!xhci_range_valid(offset, sizeof(uint8_t)))
        return false;

    reg = (volatile uint8_t *)(xhci_controller.mmio + offset);
    *reg = value;
    return true;
}

static bool xhci_write32_checked(
    uint32_t offset,
    uint32_t value
)
{
    volatile uint32_t *reg;

    if (!xhci_range_valid(
        offset,
        sizeof(uint32_t)))
    {
        return false;
    }

    reg = (volatile uint32_t *)(
        xhci_controller.mmio + offset
    );

    *reg = value;

    return true;
}

static bool xhci_read16_checked(
    uint32_t offset,
    uint16_t *value
)
{
    volatile uint16_t *reg;

    if (value == 0)
        return false;

    if (!xhci_range_valid(
        offset,
        sizeof(uint16_t)))
    {
        return false;
    }

    reg = (volatile uint16_t *)(
        xhci_controller.mmio + offset
    );

    *value = *reg;

    return true;
}

static bool xhci_write64(
    uint32_t offset,
    uint64_t value
)
{
    if (!xhci_range_valid(
        offset,
        sizeof(uint64_t)))
    {
        return false;
    }

    // The current OS uses 32-bit DMA addresses, but xHCI registers are 64-bit.
    if (!xhci_write32_checked(
        offset,
        (uint32_t)value))
    {
        return false;
    }

    if (!xhci_write32_checked(
        offset + 4u,
        (uint32_t)(
            value >> 32
        )))
    {
        return false;
    }

    return true;
}

void xhci_zero(void *address, uint32_t size)
{
    uint8_t *bytes;
    uint32_t i;

    if (address == 0)
        return;

    bytes = (uint8_t *)address;

    for (i = 0; i < size; ++i)
        bytes[i] = 0;
}

static uint32_t xhci_portsc_offset(
    uint8_t port_id
)
{
    if (port_id == 0)
        return 0;

    return
        xhci_controller.cap_length +
        XHCI_PORTSC_BASE +
        ((uint32_t)(port_id - 1u) *
         XHCI_PORTSC_STRIDE);
}

static uint8_t xhci_port_speed(
    uint32_t status
)
{
    return (uint8_t)(
        (status &
         XHCI_PORTSC_SPEED_MASK) >>
        XHCI_PORTSC_SPEED_SHIFT
    );
}

static void xhci_update_port_state(
    uint8_t port_id,
    uint32_t status,
    XHCI_PORT_STATE *port
)
{
    if (port == 0)
        return;

    if (port_id == 0)
        return;

    if (port_id > xhci_controller.max_ports)
        return;

    port->port_id = port_id;
    port->status = status;

    port->connected =
    (status & XHCI_PORTSC_CCS) != 0;

    port->enabled =
    (status & XHCI_PORTSC_PED) != 0;

    port->resetting =
    (status & XHCI_PORTSC_PR) != 0;

    port->speed =
    xhci_port_speed(status);

    port->connect_change =
    (status & XHCI_PORTSC_CSC) != 0;

    port->enable_change =
    (status & XHCI_PORTSC_PEC) != 0;

    port->reset_change =
    (status & XHCI_PORTSC_PRC) != 0;
}

static uint32_t xhci_get_scratchpad_count(
    uint32_t hcsparams2
)
{
    uint32_t high;
    uint32_t low;

    high =
        (hcsparams2 &
         XHCI_HCSPARAMS2_SCRATCHPAD_HI_MASK) >>
        XHCI_HCSPARAMS2_SCRATCHPAD_HI_SHIFT;

    low =
        (hcsparams2 &
         XHCI_HCSPARAMS2_SCRATCHPAD_LO_MASK) >>
        XHCI_HCSPARAMS2_SCRATCHPAD_LO_SHIFT;

    return (high << 5) | low;
}

static bool xhci_select_page_size(
    uint32_t supported,
    uint32_t *page_size
)
{
    uint32_t bit;

    if (page_size == 0)
        return false;

    supported &= XHCI_PAGESIZE_MASK;

    if (supported == 0)
        return false;

    // Select the smallest supported page size. bit 0 = 4 KiB. bit 1 = 8 KiB. bit 2 = 16 KiB.
    for (bit = 0; bit < 16u; ++bit)
    {
        if ((supported & (1u << bit)) != 0)
        {
            *page_size =
                0x1000u << bit;

            return true;
        }
    }

    return false;
}

static bool xhci_wait_halted(
    bool halted
)
{
    uint32_t i;
    uint32_t status;

    for (i = 0; i < XHCI_TIMEOUT; ++i)
    {
        if (!xhci_read32_checked(   // wait for HCH=1 before clearing RUN.
            xhci_controller.cap_length +
            XHCI_OP_USBSTS,
            &status))
        {
            kprintf("xhci_wait_halted: xhci_read32_checked!\n");
            return false;
        }

        if ((status & XHCI_USBSTS_HCE) != 0)
        {
            kprintf("xhci_wait_halted: XHCI_USBSTS_HCE!\n");
            return false;
        }

        if (halted)
        {
            if ((status & XHCI_USBSTS_HCH) != 0)
                return true;
        }
        else
        {
            if ((status & XHCI_USBSTS_HCH) == 0)
                return true;
        }

        xhci_delay_1ms();

    }

    kprintf("xhci_wait_haltedt: FAILED!\n");
    return false;
}

static bool xhci_wait_cnr_clear(void)
{
    uint32_t i;
    uint32_t status;

    for (i = 0; i < XHCI_TIMEOUT; ++i)
    {
        if (!xhci_read32_checked(
            xhci_controller.cap_length +
            XHCI_OP_USBSTS,
            &status))
        {
            return false;
        }

        if ((status & XHCI_USBSTS_CNR) == 0)
            return true;

        xhci_delay_1ms();
    }

    return false;
}

//NOTE: Linux has historically had controller-specific handling around this, including a ~1 ms delay on some Intel controllers after xHCI reset.
static bool xhci_reset(void)
{
    uint32_t command;
    uint32_t status;
    uint32_t i;

    if (!xhci_read32_checked(
        xhci_controller.cap_length +
        XHCI_OP_USBCMD,
        &command))
    {
        kprintf("xHCI reset: read USBCMD failed\n");
        return false;
    }

    command &= ~XHCI_USBCMD_RUN;
    command &= ~XHCI_USBCMD_INTE;

    if (!xhci_write32_checked(
        xhci_controller.cap_length +
        XHCI_OP_USBCMD,
        command))
    {
        kprintf("xHCI reset: stop failed\n");
        return false;
    }

    if (!xhci_wait_halted(true))
    {
        kprintf("xHCI reset: controller did not halt\n");

        if (xhci_read32_checked(xhci_controller.cap_length + XHCI_OP_USBCMD, &command) && xhci_read32_checked(xhci_controller.cap_length + XHCI_OP_USBSTS, &status))
        {
            kprintf("xHCI reset: USBCMD=%08x USBSTS=%08x\n", command, status);
        }

        return false;
    }

    if (!xhci_read32_checked(
        xhci_controller.cap_length +
        XHCI_OP_USBCMD,
        &command))
    {
        kprintf("xHCI reset: reread USBCMD failed\n");
        return false;
    }

    command |= XHCI_USBCMD_HCRST;

    if (!xhci_write32_checked(
        xhci_controller.cap_length +
        XHCI_OP_USBCMD,
        command))
    {
        kprintf("xHCI reset: HCRST write failed\n");
        return false;
    }

    for (i = 0; i < XHCI_TIMEOUT; ++i)
    {
        if (!xhci_read32_checked(
            xhci_controller.cap_length +
            XHCI_OP_USBCMD,
            &command))
        {
            return false;
        }

        if ((command & XHCI_USBCMD_HCRST) == 0)
            break;

        xhci_delay_1ms();
    }

    if (command & XHCI_USBCMD_HCRST)
    {
        kprintf(
            "xHCI reset: HCRST timeout\n"
        );
        return false;
    }


    //xhci_delay_1ms(); // TEST to fix the BUG: USB-Stick is hanging up, right after booting the OS. Do we need it still? Remove it? I guess not...


    for (i = 0; i < XHCI_TIMEOUT; ++i)
    {
        if (!xhci_read32_checked(
            xhci_controller.cap_length +
            XHCI_OP_USBSTS,
            &status))
        {
            return false;
        }

        if ((status & XHCI_USBSTS_HCE) != 0)
        {
            kprintf(
                "xHCI reset: HCE USBSTS=%08x\n",
                status
            );
            return false;
        }

        if ((status & XHCI_USBSTS_CNR) == 0)
        {
            return true;
        }

        xhci_delay_1ms();
    }

    kprintf(
        "xHCI reset: CNR timeout\n"
    );

    return false;
}

static bool xhci_init_dma(void)
{
    uint32_t dcbaa_size;
    uint32_t command_ring_size;
    uint32_t event_ring_size;
    uint32_t erst_size;

    uint32_t scratchpad_array_size;
    uint32_t scratchpad_buffer_size;

    uint32_t i;

    uint64_t *scratchpad_array;

    dcbaa_size =
    (XHCI_MAX_DEVICE_SLOTS + 1u) *
    sizeof(uint64_t);

    // DCBAA has 256 entries. Entry 0 is used for the Scratchpad Buffer Array. XHCI_MAX_DEVICE_SLOTS is 256u NOTE reduced that
    // dcbaa_size =
    //     XHCI_MAX_DEVICE_SLOTS *
    //     sizeof(uint64_t);


    command_ring_size =
        XHCI_COMMAND_RING_TRBS *
        XHCI_TRB_SIZE;


    event_ring_size =
        XHCI_EVENT_RING_TRBS *
        XHCI_TRB_SIZE;


    erst_size =
        XHCI_EVENT_RING_SEGMENTS *
        XHCI_ERST_ENTRY_SIZE;


    if (!dma_alloc(
        dcbaa_size,
        64u,
        &xhci_controller.dma.dcbaa))
    {
        kprintf("xHCI DMA: DCBAA FAILED\n");
        return false;
    }

    xhci_zero(
        xhci_controller.dma.dcbaa.address,
        xhci_controller.dma.dcbaa.size
    );

    // Command Ring
    if (!dma_alloc(
        command_ring_size,
        64u,
        &xhci_controller.dma.command_ring))
    {
        kprintf("xHCI DMA: command_ring FAILED\n");
        return false;
    }

    xhci_zero(
        xhci_controller.dma.command_ring.address,
        xhci_controller.dma.command_ring.size
    );


    // Event Ring
    if (!dma_alloc(
        event_ring_size,
        64u,
        &xhci_controller.dma.event_ring))
    {
        kprintf("xHCI DMA: event_ring FAILED\n");
        return false;
    }

    xhci_zero(
        xhci_controller.dma.event_ring.address,
        xhci_controller.dma.event_ring.size
    );

    // Event Ring Segment Table
    if (!dma_alloc(
        erst_size,
        64u,
        &xhci_controller.dma.erst))
    {
        kprintf("xHCI DMA: erst FAILED\n");
        return false;
    }

    xhci_zero(
        xhci_controller.dma.erst.address,
        xhci_controller.dma.erst.size
    );

    // Scratchpads
    // Scratchpad buffers are only needed if HCSParams2 says the controller requires them.
    xhci_controller.dma.scratchpad_count =
        xhci_controller.max_scratchpads;

    if (xhci_controller.max_scratchpads != 0)
    {
        scratchpad_array_size =
            xhci_controller.max_scratchpads *
            sizeof(uint64_t);


        // Each scratchpad is one xHCI page.
        uint64_t scratchpad_size64;

        scratchpad_size64 =
        (uint64_t)xhci_controller.max_scratchpads *
        xhci_controller.page_size;

        if (scratchpad_size64 > UINT32_MAX)
        {
            kprintf("xHCI DMA: scratchpad_size64 > UINT32_MAX\n");
            return false;
        }
        scratchpad_buffer_size =
        (uint32_t)scratchpad_size64;


        if (!dma_alloc(
            scratchpad_array_size,
            64u,
            &xhci_controller.dma.scratchpad_array))
        {
            kprintf("xHCI DMA: scratchpad_array FAILED\n");
            return false;
        }

        xhci_zero(
            xhci_controller.dma.scratchpad_array.address,
            xhci_controller.dma.scratchpad_array.size
        );


        if (!dma_alloc(
            scratchpad_buffer_size,
            xhci_controller.page_size,
            &xhci_controller.dma.scratchpad_buffers))
        {
            kprintf("xHCI DMA: scratchpad_buffers FAILED\n");
            return false;
        }

        xhci_zero(
            xhci_controller.dma.scratchpad_buffers.address,
            xhci_controller.dma.scratchpad_buffers.size
        );

        // Fill Scratchpad Buffer Array. Entry N points to the physical address of scratchpad N.
        scratchpad_array =
            (uint64_t *)
            xhci_controller.dma.scratchpad_array.address;

        for (i = 0;
             i < xhci_controller.max_scratchpads;
             ++i)
        {
            uint32_t address;

            address =
                xhci_controller.dma.scratchpad_buffers.physical +
                (i * xhci_controller.page_size);

            scratchpad_array[i] =
                (uint64_t)address;
        }

        // DCBAA entry zero points to the Scratchpad Buffer Array.
        {
            uint64_t *dcbaa;

            dcbaa =
                (uint64_t *)
                xhci_controller.dma.dcbaa.address;

            dcbaa[0] =
                (uint64_t)
                xhci_controller.dma.scratchpad_array.physical;
        }
    }

    // Initial ring state. xHCI producer/consumer cycle state begins at 1.
    xhci_controller.dma.command_ring_enqueue = 0;
    xhci_controller.dma.event_ring_dequeue = 0;

    xhci_controller.dma.command_cycle = 1;
    xhci_controller.dma.event_cycle = 1;

    return true;
}

//BEGIN Command Ring
static bool xhci_initialize_command_ring(void)
{
    uint8_t *ring;
    uint32_t link_offset;
    uint32_t link_control;
    uint64_t physical;

    if (xhci_controller.dma.command_ring.address == 0)
        return false;

    if (xhci_controller.dma.command_ring.physical == 0)
        return false;

    if ((xhci_controller.dma.command_ring.physical &
         0x3Fu) != 0)
    {
        kprintf(
            "CMD ALIGN %08x\n",
            (uint32_t)
            xhci_controller.dma.command_ring.physical
        );

        return false;
    }

    ring =
        (uint8_t *)
        xhci_controller.dma.command_ring.address;

    xhci_zero(
        ring,
        xhci_controller.dma.command_ring.size
    );

    link_offset =
        (XHCI_COMMAND_RING_TRBS - 1u) *
        XHCI_TRB_SIZE;

    physical =
        (uint64_t)
        xhci_controller.dma.command_ring.physical;

    *(volatile uint32_t *)(ring + link_offset + 0u) =
        (uint32_t)physical;

    *(volatile uint32_t *)(ring + link_offset + 4u) =
        (uint32_t)(physical >> 32);

    *(volatile uint32_t *)(ring + link_offset + 8u) =
        0;

    link_control =
        XHCI_TRB_LINK_TC |
        XHCI_TRB_CYCLE |
        (XHCI_TRB_TYPE_LINK <<
         XHCI_TRB_TYPE_SHIFT);

    *(volatile uint32_t *)(ring + link_offset + 12u) =
        link_control;

    xhci_controller.dma.command_ring_enqueue = 0;

    xhci_controller.dma.command_cycle = 1;

    return true;
}

static bool xhci_command_ring_prepare(
    uint32_t *index
)
{
    uint8_t *ring;
    uint32_t *control;
    uint32_t current;
    uint32_t link_offset;
    uint32_t link_control;

    if (index == 0)
        return false;

    if (xhci_controller.dma.command_ring.address == 0)
        return false;

    current =
        xhci_controller.dma.command_ring_enqueue;

    if (current >= XHCI_COMMAND_RING_TRBS)
        return false;

    if (current != XHCI_COMMAND_RING_TRBS - 1u)
    {
        *index = current;
        return true;
    }

    ring =
        (uint8_t *)
        xhci_controller.dma.command_ring.address;

    link_offset =
        (XHCI_COMMAND_RING_TRBS - 1u) *
        XHCI_TRB_SIZE;

    control =
        (uint32_t *)(ring + link_offset + 12u);

    link_control =
        XHCI_TRB_LINK_TC |
        (XHCI_TRB_TYPE_LINK <<
         XHCI_TRB_TYPE_SHIFT) |
        (xhci_controller.dma.command_cycle &
         XHCI_TRB_CYCLE);

    __asm__ volatile("" ::: "memory");

    *control =
        link_control;

    __asm__ volatile("" ::: "memory");

    xhci_controller.dma.command_cycle ^= 1u;

    xhci_controller.dma.command_ring_enqueue = 0;

    *index = 0;

    return true;
}

static bool xhci_command_ring_advance(void)
{
    uint32_t index;

    index =
    xhci_controller.dma.command_ring_enqueue;

    if (index >= XHCI_COMMAND_RING_TRBS - 1u)
        return false;

    xhci_controller.dma.command_ring_enqueue =
    index + 1u;

    return true;
}

static void xhci_context_zero(
    void *context
)
{
    if (context == 0)
        return;

    xhci_zero(
        context,
        xhci_controller.context_size
    );
}

static void xhci_zero_context_array(
    void *context,
    uint32_t count
)
{
    uint8_t *base;
    uint32_t i;

    if (context == 0)
        return;

    base =
    (uint8_t *)context;

    for (i = 0; i < count; ++i)
    {
        xhci_context_zero(
            base +
            (i * xhci_controller.context_size)
        );
    }
}

static uint16_t xhci_ep0_max_packet_size(
    uint8_t speed
)
{
    switch (speed)
    {
        case XHCI_PORT_SPEED_LOW:
            return 8u;

        case XHCI_PORT_SPEED_FULL:
            return 8u;

        case XHCI_PORT_SPEED_HIGH:
            return 64u;

        case XHCI_PORT_SPEED_SUPER:
            return 512u;

        case XHCI_PORT_SPEED_SUPER_PLUS:
            return 512u;

        default:
            return 0;
    }
}

static bool xhci_initialize_ep0_ring(
    XHCI_DEVICE *device
)
{
    uint8_t *ring;
    uint32_t link_offset;
    uint32_t *control;

    if (device == 0)
        return false;

    if (device->ep0_ring.address == 0)
        return false;

    if (device->ep0_ring.physical == 0)
        return false;

    ring =
    (uint8_t *)
    device->ep0_ring.address;

    xhci_zero(
        ring,
        device->ep0_ring.size
    );

    link_offset =
    (XHCI_EP0_RING_TRBS - 1u) *
    XHCI_TRB_SIZE;

    *(uint32_t *)(ring + link_offset + 0u) =
    device->ep0_ring.physical;

    *(uint32_t *)(ring + link_offset + 4u) =
    0;

    *(uint32_t *)(ring + link_offset + 8u) =
    0;

    control =
    (uint32_t *)(ring + link_offset + 12u);

    *control =
    (XHCI_TRB_TYPE_LINK <<
     XHCI_TRB_TYPE_SHIFT) |
    XHCI_TRB_LINK_TC |
    XHCI_TRB_CYCLE;

    device->ep0_ring_enqueue = 0;
    device->ep0_ring_cycle = 1;

    return true;
}

static void xhci_ep0_ring_advance(
    XHCI_DEVICE *device
)
{
    uint8_t *ring;
    uint32_t link_offset;
    uint32_t *control;

    if (device == 0)
        return;

    if (device->ep0_ring.address == 0)
        return;

    if (device->ep0_ring_enqueue >= XHCI_EP0_RING_TRBS - 2u)
    {
        ring =
        (uint8_t *)
        device->ep0_ring.address;

        link_offset =
        (XHCI_EP0_RING_TRBS - 1u) *
        XHCI_TRB_SIZE;

        control =
        (uint32_t *)(
            ring +
            link_offset +
            12u
        );

        *control = (*control & ~XHCI_TRB_CYCLE) | (device->ep0_ring_cycle & XHCI_TRB_CYCLE);

        device->ep0_ring_cycle ^= 1u;

        device->ep0_ring_enqueue = 0;
    }
    else
    {
        ++device->ep0_ring_enqueue;
    }
}

static bool xhci_ep0_get_trb(
    XHCI_DEVICE *device,
    uint32_t index,
    uint8_t **trb
)
{
    if (device == 0)
    {
        kprintf("[xhci_ep0_get_trb device == 0!]");
        return false;
    }

    if (trb == 0)
    {
        kprintf("[xhci_ep0_get_trb trb == 0!]");
        return false;
    }

    if (index >= XHCI_EP0_RING_TRBS - 1u)
    {
        kprintf("[xhci_ep0_get_trb index >= XHCI_EP0_RING_TRBS - 1u!]");
        return false;
    }

    if (device->ep0_ring.address == 0)
    {
        kprintf("[xhci_ep0_get_trb device->ep0_ring.address == 0!]");
        return false;
    }

    *trb = (uint8_t *)device->ep0_ring.address + (index * XHCI_TRB_SIZE);

    return true;
}

static bool xhci_ring_ep0_doorbell(
    uint8_t slot_id
)
{
    uint32_t offset;

    if (slot_id == 0)
        return false;

    if (slot_id > xhci_controller.max_slots)
        return false;

    offset =
    xhci_controller.dboff +
    ((uint32_t)slot_id * 4u);

    if (!xhci_range_valid(
        offset,
        sizeof(uint32_t)))
    {
        return false;
    }

    *(volatile uint32_t *)(
        xhci_controller.mmio +
        offset
    ) = 1u;

    return true;
}


static bool xhci_submit_get_descriptor(
    XHCI_DEVICE *device,
    uint8_t descriptor_type,
    uint8_t descriptor_index,
    uint16_t length,
    uint64_t *status_trb_address
)
{
    uint8_t *setup;
    uint8_t *data;
    uint8_t *status;

    uint32_t setup_control;
    uint32_t data_control;
    uint32_t status_control;

    uint32_t setup_index;
    uint32_t data_index;
    uint32_t status_index;

    uint32_t w_value;
    uint32_t td_size;

    if (device == 0)
        return false;

    if (status_trb_address == 0)
        return false;

    if (!device->allocated)
        return false;

    if (!device->addressed)
        return false;

    if (device->slot_id == 0)
        return false;

    if (length == 0)
        return false;

    if (device->max_packet_size0 == 0)
    {
        kprintf("[xhci_submit_get_descriptor max_packet_size0 == 0!]");
        return false;
    }

    if (device->descriptor_buffer.address == 0)
    {
        if (!dma_alloc(
            4096u,
            64u,
            &device->descriptor_buffer))
        {
            return false;
        }
    }

    if (device->descriptor_buffer.size < length)
        return false;

    xhci_zero(
        device->descriptor_buffer.address,
        device->descriptor_buffer.size
    );

    setup_index =
        device->ep0_ring_enqueue;

    if (setup_index >=
        XHCI_EP0_RING_TRBS - 1u)
    {
        return false;
    }

    if (!xhci_ep0_get_trb(
        device,
        setup_index,
        &setup))
    {
        return false;
    }

    w_value =
        ((uint32_t)descriptor_type << 8) |
        (uint32_t)descriptor_index;

    *(uint32_t *)(setup + 0u) =
        0x80u |
        (0x06u << 8) |
        (w_value << 16);

    *(uint32_t *)(setup + 4u) =
        ((uint32_t)length << 16);

    *(uint32_t *)(setup + 8u) =
        8u;

    setup_control =
        (XHCI_TRB_TYPE_SETUP_STAGE <<
        XHCI_TRB_TYPE_SHIFT) |
        (1u << 6) |
        (3u << 16) |
        device->ep0_ring_cycle;

    *(volatile uint32_t *)(setup + 12u) =
        setup_control;

    __asm__ volatile("" ::: "memory");

    xhci_ep0_ring_advance(device);

    data_index =
        device->ep0_ring_enqueue;

    if (!xhci_ep0_get_trb(
        device,
        data_index,
        &data))
    {
        return false;
    }

    *(uint32_t *)(data + 0u) =
        (uint32_t)
        device->descriptor_buffer.physical;

    *(uint32_t *)(data + 4u) =
        (uint32_t)(
            (uint64_t)
            device->descriptor_buffer.physical >> 32
        );

    *(uint32_t *)(data + 8u) =
        length;

    td_size =
        ((uint32_t)length +
         (uint32_t)device->max_packet_size0 - 1u) /
        (uint32_t)device->max_packet_size0;

    if (td_size != 0)
        --td_size;

    if (td_size > 31u)
        td_size = 31u;

    data_control =
        (XHCI_TRB_TYPE_DATA_STAGE <<
        XHCI_TRB_TYPE_SHIFT) |
        (td_size << 17) |
        (1u << 16) |
        (1u << 2) |
        device->ep0_ring_cycle;

    *(volatile uint32_t *)(data + 12u) =
        data_control;

    __asm__ volatile("" ::: "memory");

    xhci_ep0_ring_advance(device);

    status_index =
        device->ep0_ring_enqueue;

    if (!xhci_ep0_get_trb(
        device,
        status_index,
        &status))
    {
        return false;
    }

    *(uint32_t *)(status + 0u) = 0;
    *(uint32_t *)(status + 4u) = 0;
    *(uint32_t *)(status + 8u) = 0;

    status_control =
        (XHCI_TRB_TYPE_STATUS_STAGE <<
        XHCI_TRB_TYPE_SHIFT) |
        device->ep0_ring_cycle;

    status_control |=
        (1u << 5);

    *(volatile uint32_t *)(status + 12u) =
        status_control;

    __asm__ volatile("" ::: "memory");

    *status_trb_address =
        (uint64_t)
        device->ep0_ring.physical +
        ((uint64_t)status_index *
        XHCI_TRB_SIZE);

    xhci_ep0_ring_advance(device);

    __asm__ volatile("" ::: "memory");

    return xhci_ring_ep0_doorbell(
        device->slot_id
    );
}

static bool xhci_submit_get_hid_report_descriptor(
    XHCI_DEVICE *device,
    uint8_t interface_number,
    uint16_t length,
    uint64_t *status_trb_address
)
{
    uint8_t *setup;
    uint8_t *data;
    uint8_t *status;

    uint32_t setup_control;
    uint32_t data_control;
    uint32_t status_control;

    uint32_t setup_index;
    uint32_t data_index;
    uint32_t status_index;
    uint32_t td_size;

    uint64_t status_address;
    uint64_t buffer_address;
    uint64_t boundary_end;

    if (device == 0)
        return false;

    if (status_trb_address == 0)
        return false;

    if (!device->allocated)
        return false;

    if (!device->addressed)
        return false;

    if (length == 0)
        return false;

    if (length > XHCI_HID_REPORT_BUFFER_SIZE)
        return false;

    if (device->max_packet_size0 == 0)
        return false;

    if (device->descriptor_buffer.address == 0)
    {
        if (!dma_alloc(
            4096u,
            64u,
            &device->descriptor_buffer))
        {
            return false;
        }
    }

    if (device->descriptor_buffer.size < length)
        return false;

    xhci_zero(
        device->descriptor_buffer.address,
        device->descriptor_buffer.size
    );

    setup_index =
        device->ep0_ring_enqueue;

    if (setup_index >=
        XHCI_EP0_RING_TRBS - 1u)
        return false;

    if (!xhci_ep0_get_trb(
        device,
        setup_index,
        &setup))
        return false;

    *(uint32_t *)(setup + 0u) =
        0x81u |
        (0x06u << 8) |
        (0x2200u << 16);

    *(uint32_t *)(setup + 4u) =
        (uint32_t)interface_number |
        ((uint32_t)length << 16);

    *(uint32_t *)(setup + 8u) =
        8u;

    setup_control =
        (XHCI_TRB_TYPE_SETUP_STAGE <<
        XHCI_TRB_TYPE_SHIFT) |
        (1u << 6) |
        (3u << 16) |
        device->ep0_ring_cycle;

    *(volatile uint32_t *)(setup + 12u) =
        setup_control;

    __asm__ volatile("" ::: "memory");

    xhci_ep0_ring_advance(device);

    data_index =
        device->ep0_ring_enqueue;

    if (!xhci_ep0_get_trb(
        device,
        data_index,
        &data))
        return false;

    buffer_address =
        (uint64_t)
        device->descriptor_buffer.physical;

    boundary_end =
        (buffer_address & ~0xFFFFull) +
        0x10000ull;

    if (buffer_address + length > boundary_end)
        return false;

    *(uint32_t *)(data + 0u) =
        (uint32_t)buffer_address;

    *(uint32_t *)(data + 4u) =
        (uint32_t)(buffer_address >> 32);

    *(uint32_t *)(data + 8u) =
        length;

    td_size =
        ((uint32_t)length +
         (uint32_t)device->max_packet_size0 - 1u) /
        (uint32_t)device->max_packet_size0;

    if (td_size != 0)
        --td_size;

    if (td_size > 31u)
        td_size = 31u;

    data_control =
        (XHCI_TRB_TYPE_DATA_STAGE <<
        XHCI_TRB_TYPE_SHIFT) |
        (td_size << 17) |
        (1u << 16) |
        (1u << 2) |
        device->ep0_ring_cycle;

    *(volatile uint32_t *)(data + 12u) =
        data_control;

    __asm__ volatile("" ::: "memory");

    xhci_ep0_ring_advance(device);

    status_index =
        device->ep0_ring_enqueue;

    if (!xhci_ep0_get_trb(
        device,
        status_index,
        &status))
        return false;

    status_address =
        (uint64_t)
        device->ep0_ring.physical +
        ((uint64_t)status_index *
        XHCI_TRB_SIZE);

    *(uint32_t *)(status + 0u) = 0;
    *(uint32_t *)(status + 4u) = 0;
    *(uint32_t *)(status + 8u) = 0;

    status_control =
        (XHCI_TRB_TYPE_STATUS_STAGE <<
        XHCI_TRB_TYPE_SHIFT) |
        (1u << 5) |
        device->ep0_ring_cycle;

    *(volatile uint32_t *)(status + 12u) =
        status_control;

    __asm__ volatile("" ::: "memory");

    *status_trb_address =
        status_address;

    xhci_ep0_ring_advance(device);

    __asm__ volatile("" ::: "memory");

    return xhci_ring_ep0_doorbell(
        device->slot_id
    );
}

static XHCI_HID_DEVICE_TYPE xhci_classify_hid_report_descriptor(
    const uint8_t *report,
    uint16_t length
)
{
    uint16_t offset;
    uint16_t usage_page;

    uint32_t usage;
    uint32_t usage_min;
    uint32_t usage_max;

    uint8_t item;
    uint8_t size;
    uint8_t type;
    uint8_t tag;
    uint8_t collection_type;

    uint32_t value;

    bool have_usage;
    bool have_usage_min;
    bool have_usage_max;

    if (report == 0)
        return XHCI_HID_DEVICE_NONE;

    if (length == 0)
        return XHCI_HID_DEVICE_NONE;

    offset = 0;
    usage_page = 0;

    usage = 0;
    usage_min = 0;
    usage_max = 0;

    have_usage = false;
    have_usage_min = false;
    have_usage_max = false;

    while (offset < length)
    {
        item = report[offset++];

        if (item == 0xFEu)
        {
            uint8_t long_size;

            if ((length - offset) < 2)
                return XHCI_HID_DEVICE_NONE;

            long_size =
            report[offset];

            offset += 2u;

            if (long_size > (length - offset))
                return XHCI_HID_DEVICE_NONE;

            offset += long_size;

            continue;
        }

        size = item & 0x03u;

        if (size == 3u)
            size = 4u;

        type =
        (item >> 2) & 0x03u;

        tag =
        item & 0xFCu;

        if (size > (length - offset))
            return XHCI_HID_DEVICE_NONE;

        value = 0;

        if (size >= 1u)
            value |= report[offset];

        if (size >= 2u)
            value |=
            (uint32_t)report[offset + 1u] << 8;

        if (size >= 3u)
            value |=
            (uint32_t)report[offset + 2u] << 16;

        if (size >= 4u)
            value |=
            (uint32_t)report[offset + 3u] << 24;

        if (type == 1u)
        {
            if (tag == 0x04u)
            {
                usage_page =
                (uint16_t)value;
            }
        }
        else if (type == 2u)
        {
            if (tag == 0x08u)
            {
                usage =
                value;

                have_usage = true;
            }
            else if (tag == 0x18u)
            {
                usage_min =
                value;

                have_usage_min = true;
            }
            else if (tag == 0x28u)
            {
                usage_max =
                value;

                have_usage_max = true;
            }
        }
        else if (type == 0u)
        {
            if (tag == 0xA0u)
            {
                collection_type =
                (uint8_t)value;

                if (collection_type == 0x01u)
                {
                    if (usage_page == 0x01u)
                    {
                        if (have_usage &&
                            (usage & 0xFFFFu) == 0x02u)
                        {
                            return XHCI_HID_DEVICE_MOUSE;
                        }

                        if (have_usage &&
                            (usage & 0xFFFFu) == 0x06u)
                        {
                            return XHCI_HID_DEVICE_KEYBOARD;
                        }

                        if (have_usage_min &&
                            have_usage_max)
                        {
                            if (usage_min <= 0x02u &&
                                usage_max >= 0x02u)
                            {
                                return XHCI_HID_DEVICE_MOUSE;
                            }

                            if (usage_min <= 0x06u &&
                                usage_max >= 0x06u)
                            {
                                return XHCI_HID_DEVICE_KEYBOARD;
                            }
                        }
                    }
                }

                have_usage = false;
                have_usage_min = false;
                have_usage_max = false;
            }
            else if (tag == 0xC0u)
            {
                have_usage = false;
                have_usage_min = false;
                have_usage_max = false;
            }
        }

        offset += size;
    }

    return XHCI_HID_DEVICE_NONE;

}

// Forward declare
static bool xhci_wait_transfer_event(
    uint8_t slot_id,
    uint8_t endpoint_id,
    uint64_t status_trb_address
);

static bool xhci_resolve_hid_report_types(
    XHCI_DEVICE *device,
    XHCI_CONFIGURATION_INFO *info
)
{
    uint32_t i;
    uint8_t *report;
    uint64_t status_trb_address;
    XHCI_HID_DEVICE_TYPE type;

    if (device == 0)
    {
        kprintf("[_hid_report device == 0!]");
        return false;
    }

    if (info == 0)
    {
        kprintf("[_hid_report Error 1!]");
        return false;
    }

    if (info->hid_interface_count == 0)
    {
        kprintf("[_hid_report Error 2!]");
        return false;
    }

    for (i = 0;
         i < info->hid_interface_count;
         ++i)
    {
        XHCI_HID_INTERFACE_INFO *hid;

        hid = &info->hid_interfaces[i];

        if (hid->interface_protocol !=
            XHCI_USB_HID_PROTOCOL_NONE)
        {
            if (hid->interface_protocol ==
                XHCI_USB_HID_PROTOCOL_KEYBOARD)
            {
                hid->type =
                    XHCI_HID_DEVICE_KEYBOARD;
            }
            else if (hid->interface_protocol ==
                     XHCI_USB_HID_PROTOCOL_MOUSE)
            {
                hid->type =
                    XHCI_HID_DEVICE_MOUSE;
            }
            else
            {
                hid->type =
                    XHCI_HID_DEVICE_NONE;
            }

            continue;
        }

        if (hid->report_descriptor_length == 0 ||
            hid->report_descriptor_length >
                XHCI_HID_REPORT_BUFFER_SIZE)
        {
            hid->type =
                XHCI_HID_DEVICE_NONE;

            continue;
        }

        if (!xhci_submit_get_hid_report_descriptor(
            device,
            hid->interface_number,
            hid->report_descriptor_length,
            &status_trb_address))
        {
            /*
             * Submission failure is not necessarily a timeout.
             * This interface cannot be classified, so continue.
             */
            hid->type =
                XHCI_HID_DEVICE_NONE;

            continue;
        }

        if (!xhci_wait_transfer_event(
            device->slot_id,
            1u,
            status_trb_address))
        {
            hid->type =
                XHCI_HID_DEVICE_NONE;

            /*
             * A timeout is different from an ordinary transfer
             * error. Abort enumeration instead of continuing to
             * submit requests after the controller has stopped
             * completing transfers in time.
             */
            if (xhci_transfer_timed_out())
            {
                kprintf(
                    "[HID report descriptor TIMEOUT slot=%u interface=%u]",
                    device->slot_id,
                    hid->interface_number
                );

                return false;
            }

            /*
             * Ordinary transfer failure: leave this interface
             * unsupported and try the remaining HID interfaces.
             */
            continue;
        }

        report =
            (uint8_t *)device->descriptor_buffer.address;

        if (report == 0)
        {
            hid->type =
                XHCI_HID_DEVICE_NONE;

            continue;
        }

        type =
            xhci_classify_hid_report_descriptor(
                report,
                hid->report_descriptor_length
            );

        if (type == XHCI_HID_DEVICE_NONE)
        {
            hid->type =
                XHCI_HID_DEVICE_NONE;

            continue;
        }

        hid->type = type;
    }

    return true;
}

static bool xhci_submit_get_device_descriptor(
    XHCI_DEVICE *device,
    uint64_t *status_trb_address
)
{
    return xhci_submit_get_descriptor(
        device,
        1u,
        0u,
        8u,
        status_trb_address
    );
}

// Forward declare
static void xhci_drain_events(void);
static bool xhci_event_queue_take_matching(
    const XHCI_EVENT_MATCH *match,
    XHCI_EVENT *event
);

static bool xhci_wait_device_descriptor(
    XHCI_DEVICE *device,
    uint64_t status_trb_address
)
{
    XHCI_EVENT event;
    XHCI_EVENT_MATCH match;
    uint32_t i;

    /*
     * Reset timeout state for this wait operation.
     * Validation and transfer-completion failures
     * are not timeouts.
     */

    xhci_controller.transfer_timeout = false;

    if (device == 0)
    {
        kprintf("[WAIT device == 0!]");
        return false;
    }

    if (status_trb_address == 0)
    {
        kprintf("[WAIT status_trb_address == 0!]");
        return false;
    }

    if (device->slot_id == 0)
    {
        kprintf("[WAIT device->slot_id == 0!]");
        return false;
    }

    match.type = XHCI_TRB_TYPE_TRANSFER_EVENT;

    match.slot_id = device->slot_id;

    match.endpoint_id = 1u;
    match.parameter = status_trb_address;

    match.match_type = true;
    match.match_slot_id = true;
    match.match_endpoint_id = true;
    match.match_parameter = true;

    for (i = 0; i < XHCI_TIMEOUT; ++i)
    {
        xhci_drain_events();

        if (!xhci_event_queue_take_matching(&match, &event))
        {
            xhci_delay_1ms();
            continue;
        }

        if (event.completion_code != XHCI_COMPLETION_SUCCESS)
        {
            /*
             * Transfer completion failed.
             * This is not a timeout.
             */

            xhci_controller.transfer_timeout = false;

            kprintf("[WAIT ...!= XHCI_COMPLETION_SUCCESS!]");
            return false;
        }

        return true;
    }

    /*
     * No matching completion arrived within the timeout.
     */

    xhci_controller.transfer_timeout = true;

    kprintf(
        "[WAIT FAIL!] Timed out after %u ms waiting for TRB address %u",
        XHCI_TIMEOUT,
        status_trb_address
    );

    return false;
}

static bool xhci_update_ep0_max_packet_size(
    XHCI_DEVICE *device,
    uint16_t max_packet_size
)
{
    uint8_t *input;
    uint32_t *control;
    uint32_t *ep0;
    uint64_t dequeue;

    if (device == 0)
        return false;

    if (!device->allocated)
        return false;

    if (device->input_context.address == 0)
        return false;

    if (device->ep0_ring.address == 0)
        return false;

    if (device->ep0_ring.physical == 0)
        return false;

    if (max_packet_size == 0)
        return false;

    input =
        (uint8_t *)
        device->input_context.address;

    xhci_zero_context_array(
        input,
        XHCI_INPUT_CONTEXT_CONTEXTS
    );

    control =
        (uint32_t *)input;

    control[0] = 0;
    control[1] = XHCI_INPUT_CONTROL_ADD_EP0;

    ep0 =
        (uint32_t *)(
            input +
            (xhci_controller.context_size * 2u)
        );

    ep0[0] = 0;

    ep0[1] =
        ((3u <<
          XHCI_EP_CONTEXT_CERR_SHIFT) &
         XHCI_EP_CONTEXT_CERR_MASK) |

        ((XHCI_EP_TYPE_CONTROL_BIDIRECTIONAL <<
          XHCI_EP_CONTEXT_TYPE_SHIFT) &
         XHCI_EP_CONTEXT_TYPE_MASK) |

        (((uint32_t)max_packet_size <<
          XHCI_EP_CONTEXT_MAX_PACKET_SHIFT) &
         XHCI_EP_CONTEXT_MAX_PACKET_MASK);

    dequeue =
        (uint64_t)
        device->ep0_ring.physical;

    dequeue |= 1ull;

    ep0[2] =
        (uint32_t)dequeue;

    ep0[3] =
        (uint32_t)(dequeue >> 32);

    ep0[4] =
        8u;

    return true;
}

static bool xhci_submit_evaluate_context(
    XHCI_DEVICE *device,
    uint64_t *command_trb_address
)
{
    uint8_t *ring;
    uint32_t index;
    uint32_t offset;
    uint32_t control;
    uint64_t input_context;

    if (device == 0)
        return false;

    if (command_trb_address == 0)
        return false;

    if (!device->allocated)
        return false;

    if (device->slot_id == 0)
        return false;

    if (device->slot_id > xhci_controller.max_slots)
        return false;

    if (device->input_context.physical == 0)
        return false;

    if (xhci_controller.dma.command_ring.address == 0)
        return false;

    if (!xhci_command_ring_prepare(&index))
        return false;

    ring =
        (uint8_t *)
        xhci_controller.dma.command_ring.address;

    offset =
        index *
        XHCI_TRB_SIZE;

    input_context =
        (uint64_t)
        device->input_context.physical;

    *(uint32_t *)(ring + offset + 0u) =
        (uint32_t)input_context;

    *(uint32_t *)(ring + offset + 4u) =
        (uint32_t)(input_context >> 32);

    *(uint32_t *)(ring + offset + 8u) =
        0;

    control =
        (XHCI_TRB_TYPE_EVALUATE_CONTEXT <<
        XHCI_TRB_TYPE_SHIFT) |
        (((uint32_t)device->slot_id <<
        XHCI_EVALUATE_CONTEXT_SLOT_SHIFT) &
        XHCI_ADDRESS_DEVICE_SLOT_MASK) |
        (xhci_controller.dma.command_cycle &
        XHCI_TRB_CYCLE);

    *(uint32_t *)(ring + offset + 12u) =
        control;

    *command_trb_address =
        (uint64_t)
        xhci_controller.dma.command_ring.physical +
        ((uint64_t)index *
        XHCI_TRB_SIZE);

    if (!xhci_command_ring_advance())
        return false;

    if (!xhci_range_valid(
        xhci_controller.dboff,
        sizeof(uint32_t)))
    {
        return false;
    }

    *(volatile uint32_t *)(
        xhci_controller.mmio +
        xhci_controller.dboff
    ) = 0;

    return true;
}

static bool xhci_wait_evaluate_context(
    XHCI_DEVICE *device,
    uint64_t command_trb_address
)
{
    XHCI_EVENT event;
    XHCI_EVENT_MATCH match;
    uint32_t i;

    if (device == 0)
        return false;

    if (command_trb_address == 0)
        return false;

    match.type =
        XHCI_TRB_TYPE_COMMAND_COMPLETION;

    match.slot_id =
        device->slot_id;

    match.endpoint_id = 0;
    match.parameter =
        command_trb_address;

    match.match_type = true;
    match.match_slot_id = true;
    match.match_endpoint_id = false;
    match.match_parameter = true;

    for (i = 0;
         i < XHCI_TIMEOUT;
         ++i)
    {
        xhci_drain_events();

        if (!xhci_event_queue_take_matching(
            &match,
            &event))
        {
            xhci_delay_1ms();
            continue;
        }

        if (event.completion_code !=
            XHCI_COMPLETION_SUCCESS)
        {
            return false;
        }

        return true;
    }

    return false;
}

static bool xhci_allocate_device(
    uint8_t slot_id,
    uint8_t root_port_id,
    uint8_t parent_slot_id,
    uint8_t parent_port_id,
    uint8_t speed,
    uint32_t route_string,
    uint8_t topology_depth
)
{
    XHCI_DEVICE *device;
    uint32_t context_size;
    uint32_t device_context_size;
    uint32_t input_context_size;
    uint32_t ring_size;

    if (slot_id == 0)
        return false;

    if (slot_id > xhci_controller.max_slots)
        return false;

    if (root_port_id == 0 ||
        root_port_id > xhci_controller.max_ports)
        return false;

    if (speed == XHCI_PORT_SPEED_UNKNOWN)
        return false;

    if (topology_depth > 5u)
        return false;

    if ((route_string & ~XHCI_SLOT_CONTEXT_ROUTE_STRING_MASK) != 0)
        return false;

    device =
        &xhci_controller.devices[
            slot_id - 1u
        ];

    if (device->allocated)
        return false;

    xhci_zero(
        device,
        sizeof(*device)
    );

    context_size =
        xhci_controller.context_size;

    device_context_size =
        context_size *
        XHCI_DEVICE_CONTEXT_CONTEXTS;

    input_context_size =
        context_size *
        XHCI_INPUT_CONTEXT_CONTEXTS;

    ring_size =
        XHCI_EP0_RING_TRBS *
        XHCI_TRB_SIZE;

    if (!dma_alloc(
        device_context_size,
        xhci_controller.page_size,
        &device->device_context))
    {
        return false;
    }

    xhci_zero(
        device->device_context.address,
        device->device_context.size
    );

    if (!dma_alloc(
        input_context_size,
        xhci_controller.page_size,
        &device->input_context))
    {
        return false;
    }

    xhci_zero(
        device->input_context.address,
        device->input_context.size
    );

    if (!dma_alloc(
        ring_size,
        64u,
        &device->ep0_ring))
    {
        return false;
    }

    if (!xhci_initialize_ep0_ring(
        device))
    {
        return false;
    }

    device->allocated = true;
    device->addressed = false;
    device->configured = false;
    device->is_hub = false;

    device->slot_id = slot_id;
    device->port_id = root_port_id;
    device->root_port_id = root_port_id;
    device->speed = speed;

    device->parent_slot_id =
        parent_slot_id;

    device->parent_port_id =
        parent_port_id;

    device->topology_depth =
        topology_depth;

    device->route_string =
        route_string;

    device->max_packet_size0 = xhci_ep0_max_packet_size(speed);

    return true;
}

static void xhci_fill_slot_topology_context(
    const XHCI_DEVICE *device,
    uint32_t *slot
)
{
    if (device == 0 || slot == 0)
        return;

    /*
     * Slot Context DWORD 2:
     *   Bits  0-7:   TT Hub Slot ID
     *   Bits  8-15:  TT Port Number
     *   Bits 16-17:  TT Think Time
     *
     * Route String and Root Hub Port Number describe
     * the device's parent topology and are initialized
     * separately in DWORDs 0 and 1.
     */
    slot[2] = 0;

    /*
     * A low/full-speed device behind a high-speed hub
     * uses that hub's Transaction Translator (TT).
     *
     * These values are determined by xhci_find_device_tt()
     * and identify the high-speed hub and the downstream
     * port to which this device is attached.
     */
    if (device->tt_valid)
    {
        slot[2] |=
        (((uint32_t)device->tt_hub_slot_id <<
        XHCI_SLOT_CONTEXT_TT_HUB_SLOT_SHIFT) &
        XHCI_SLOT_CONTEXT_TT_HUB_SLOT_MASK);

        slot[2] |=
        (((uint32_t)device->tt_port_id <<
        XHCI_SLOT_CONTEXT_TT_PORT_SHIFT) &
        XHCI_SLOT_CONTEXT_TT_PORT_MASK);
    }

    /*
     * TT Think Time describes the high-speed hub itself.
     * Do not copy device->tt_think_time here: that field
     * describes the TT of an ancestor hub for a downstream
     * low/full-speed device.
     *
     * The hub descriptor must have been parsed before this
     * hub context is configured for the Think Time to be
     * available. During initial Address Device, it can
     * legitimately still be zero.
     */
    if (device->is_hub &&
        device->speed == XHCI_PORT_SPEED_HIGH)
    {
        slot[2] |=
        (((uint32_t)device->hub_tt_think_time <<
        XHCI_SLOT_CONTEXT_TT_THINK_TIME_SHIFT) &
        XHCI_SLOT_CONTEXT_TT_THINK_TIME_MASK);
    }
}


static bool xhci_initialize_input_context(
    XHCI_DEVICE *device
)
{
    uint8_t *input;
    uint8_t *output;
    uint32_t *control;
    uint32_t *slot;
    uint32_t *ep0;
    uint64_t dequeue;
    uint16_t max_packet_size;
    uint32_t context_size;
    uint32_t required_input_size;
    uint32_t required_output_size;

    if (device == 0)
        return false;

    if (!device->allocated)
        return false;

    context_size = xhci_controller.context_size;

    if (context_size != 32u && context_size != 64u)
        return false;

    required_input_size =
        context_size * XHCI_INPUT_CONTEXT_CONTEXTS;

    required_output_size =
        context_size * XHCI_DEVICE_CONTEXT_CONTEXTS;

    if (device->input_context.address == 0 ||
        device->input_context.physical == 0 ||
        device->input_context.size < required_input_size)
        return false;

    if ((device->input_context.physical & 0x3Fu) != 0)
        return false;

    if (device->device_context.address == 0 ||
        device->device_context.physical == 0 ||
        device->device_context.size < required_output_size)
        return false;

    if ((device->device_context.physical & 0x3Fu) != 0)
        return false;

    if (device->ep0_ring.address == 0 ||
        device->ep0_ring.physical == 0)
        return false;

    if ((device->ep0_ring.physical & 0x0Fu) != 0)
        return false;

    if (device->slot_id == 0 ||
        device->slot_id > xhci_controller.max_slots)
        return false;

    if (device->root_port_id == 0 ||
        device->root_port_id > xhci_controller.max_ports)
        return false;

    if ((device->route_string &
         ~XHCI_SLOT_CONTEXT_ROUTE_STRING_MASK) != 0)
        return false;

    max_packet_size =
        xhci_ep0_max_packet_size(device->speed);

    if (max_packet_size == 0)
        return false;

    input = (uint8_t *)device->input_context.address;
    output = (uint8_t *)device->device_context.address;

    xhci_zero(output, required_output_size);
    xhci_zero(input, required_input_size);

    control = (uint32_t *)input;

    control[0] = 0;
    control[1] =
        XHCI_INPUT_CONTROL_ADD_SLOT |
        XHCI_INPUT_CONTROL_ADD_EP0;

    slot = (uint32_t *)(input + context_size);

    slot[0] =
        device->route_string &
        XHCI_SLOT_CONTEXT_ROUTE_STRING_MASK;

    slot[0] |=
        ((uint32_t)device->speed <<
         XHCI_SLOT_CONTEXT_SPEED_SHIFT) &
        XHCI_SLOT_CONTEXT_SPEED_MASK;

    if (device->is_hub)
    {
        slot[0] |= XHCI_SLOT_CONTEXT_HUB;

        if (device->hub_multi_tt)
            slot[0] |= XHCI_SLOT_CONTEXT_MTT;
    }

    slot[0] |=
        (1u << XHCI_SLOT_CONTEXT_CONTEXT_ENTRIES_SHIFT) &
        XHCI_SLOT_CONTEXT_CONTEXT_ENTRIES_MASK;

    slot[1] =
        ((uint32_t)device->root_port_id <<
         XHCI_SLOT_CONTEXT_ROOT_HUB_PORT_SHIFT) &
        XHCI_SLOT_CONTEXT_ROOT_HUB_PORT_MASK;

    xhci_fill_slot_topology_context(device, slot);

    ep0 = (uint32_t *)(input + context_size * 2u);

    ep0[0] = 0;

    ep0[1] =
        (3u << XHCI_EP_CONTEXT_CERR_SHIFT) &
        XHCI_EP_CONTEXT_CERR_MASK;

    ep0[1] |=
        (XHCI_EP_TYPE_CONTROL_BIDIRECTIONAL <<
         XHCI_EP_CONTEXT_TYPE_SHIFT) &
        XHCI_EP_CONTEXT_TYPE_MASK;

    ep0[1] |=
        ((uint32_t)max_packet_size <<
         XHCI_EP_CONTEXT_MAX_PACKET_SHIFT) &
        XHCI_EP_CONTEXT_MAX_PACKET_MASK;

    dequeue = (uint64_t)device->ep0_ring.physical;
    dequeue &= ~0x0Full;
    dequeue |= 1ull;

    ep0[2] = (uint32_t)dequeue;
    ep0[3] = (uint32_t)(dequeue >> 32);
    ep0[4] = 8u;

    __asm__ volatile("" ::: "memory");

    return true;
}

static bool xhci_install_device_context(
    XHCI_DEVICE *device
)
{
    uint64_t *dcbaa;
    uint64_t value;

    if (device == 0)
        return false;

    if (!device->allocated)
        return false;

    if (device->slot_id == 0)
        return false;

    if (device->slot_id > xhci_controller.max_slots)
        return false;

    if (device->device_context.address == 0)
        return false;

    if (device->device_context.physical == 0)
        return false;

    if ((device->device_context.physical & 0x3Fu) != 0)
        return false;

    dcbaa =
        (uint64_t *)
        xhci_controller.dma.dcbaa.address;

    if (dcbaa == 0)
        return false;

    value =
        (uint64_t)
        device->device_context.physical;

    dcbaa[device->slot_id] =
        value;

    __asm__ volatile("" ::: "memory");

    if (dcbaa[device->slot_id] != value)
        return false;

    __asm__ volatile("" ::: "memory");

    return true;
}

static bool xhci_submit_address_device_command(
    XHCI_DEVICE *device,
    uint64_t *command_trb_address
)
{
    volatile uint32_t *trb;
    uint32_t index;
    uint32_t control;
    uint64_t input_context;

    if (device == 0)
        return false;

    if (command_trb_address == 0)
        return false;

    if (!device->allocated)
        return false;

    if (device->slot_id == 0)
        return false;

    if (device->slot_id > xhci_controller.max_slots)
        return false;

    if (device->input_context.physical == 0)
        return false;

    if ((device->input_context.physical & 0x3Fu) != 0)
        return false;

    if (xhci_controller.dma.command_ring.address == 0)
        return false;

    if (!xhci_command_ring_prepare(&index))
        return false;

    trb =
        (volatile uint32_t *)
        ((uint8_t *)
        xhci_controller.dma.command_ring.address +
        (index * XHCI_TRB_SIZE));

    input_context =
        (uint64_t)
        device->input_context.physical;

    trb[0] =
        (uint32_t)input_context;

    trb[1] =
        (uint32_t)(input_context >> 32);

    trb[2] =
        0;

    control =
        (XHCI_TRB_TYPE_ADDRESS_DEVICE <<
        XHCI_TRB_TYPE_SHIFT) |
        (((uint32_t)device->slot_id <<
        XHCI_ADDRESS_DEVICE_SLOT_SHIFT) &
        XHCI_ADDRESS_DEVICE_SLOT_MASK) |
        (xhci_controller.dma.command_cycle &
        XHCI_TRB_CYCLE);

    control &=
        ~XHCI_ADDRESS_DEVICE_BSR;

    __asm__ volatile("" ::: "memory");

    trb[3] =
        control;

    __asm__ volatile("" ::: "memory");

    *command_trb_address =
        (uint64_t)
        xhci_controller.dma.command_ring.physical +
        ((uint64_t)index *
        XHCI_TRB_SIZE);

    if (!xhci_command_ring_advance())
        return false;

    __asm__ volatile("" ::: "memory");

    if (!xhci_range_valid(
        xhci_controller.dboff,
        sizeof(uint32_t)))
    {
        return false;
    }

    *(volatile uint32_t *)(
        xhci_controller.mmio +
        xhci_controller.dboff
    ) = 0;

    __asm__ volatile("" ::: "memory");

    return true;
}

static uint8_t xhci_get_device_address(
    const XHCI_DEVICE *device
)
{
    uint8_t *context;
    uint32_t *slot;

    if (device == 0)
        return 0;

    if (device->device_context.address == 0)
        return 0;

    context =
    (uint8_t *)
    device->device_context.address;

    slot =
    (uint32_t *)context;

    return (uint8_t)(
        slot[3] & 0xFFu
    );
}

static bool xhci_find_device_tt(
    XHCI_DEVICE *device
)
{
    XHCI_DEVICE *current;
    XHCI_DEVICE *child;
    uint8_t slot_id;

    if (device == 0)
        return false;

    device->tt_hub_slot_id = 0;
    device->tt_port_id = 0;
    device->tt_think_time = 0;
    device->tt_valid = false;

    if (device->speed != XHCI_PORT_SPEED_LOW &&
        device->speed != XHCI_PORT_SPEED_FULL)
    {
        return true;
    }

    child = device;
    slot_id = device->parent_slot_id;

    while (slot_id != 0)
    {
        if (slot_id > xhci_controller.max_slots)
            return false;

        current =
        &xhci_controller.devices[slot_id - 1u];

        if (!current->allocated ||
            !current->addressed)
        {
            return false;
        }

        if (current->is_hub &&
            current->speed == XHCI_PORT_SPEED_HIGH)
        {
            if (child->parent_port_id == 0)
                return false;

            device->tt_hub_slot_id = current->slot_id;
            device->tt_port_id = child->parent_port_id;

            /*
             * TT Think Time is encoded in 2 bits.
             * hub_tt_think_time is decoded from
             * wHubCharacteristics when configuring
             * the high-speed hub.
             */
            device->tt_think_time =
            current->hub_tt_think_time & 0x03u;

            device->tt_valid = true;

            return true;
        }

        child = current;
        slot_id = current->parent_slot_id;
    }

    /*
     * No high-speed hub was found. This is valid for a
     * low/full-speed device directly attached to a root port.
     */
    return true;
}

bool xhci_address_device_path(uint8_t slot_id, uint8_t root_port_id, uint8_t parent_slot_id, uint8_t parent_port_id, uint8_t speed)
{
    XHCI_DEVICE *device;
    XHCI_EVENT event;
    XHCI_EVENT_MATCH match;
    uint64_t command_trb_address;
    uint32_t i;
    uint32_t route_string;
    uint8_t topology_depth;
    bool command_submitted;
    bool slot_released;
    bool command_timed_out;

    command_submitted = false;
    slot_released = false;
    command_timed_out = false;
    xhci_controller.address_timeout = false;

    if (slot_id == 0)                                                   return false;
    if (slot_id > xhci_controller.max_slots)                            return false;
    if (root_port_id == 0 || root_port_id > xhci_controller.max_ports)  return false;
    if (speed == XHCI_PORT_SPEED_UNKNOWN)                               return false;

    topology_depth = 0;
    route_string = 0;

    if (parent_slot_id != 0)
    {
        XHCI_DEVICE *parent;

        if (parent_slot_id > xhci_controller.max_slots)     return false;
        if (parent_port_id == 0 || parent_port_id > 15u)    return false;

        parent = &xhci_controller.devices[parent_slot_id - 1u];

        if (!parent->allocated || !parent->addressed || !parent->is_hub || !parent->configured)     return false;
        if (parent->topology_depth >= 5u)   return false;

        topology_depth = parent->topology_depth + 1u;

        route_string = parent->route_string | ((uint32_t)parent_port_id << (parent->topology_depth * 4u));
    }

    device = &xhci_controller.devices[slot_id - 1u];

    if (!device->allocated)
    {
        if (!xhci_allocate_device(
            slot_id,
            root_port_id,
            parent_slot_id,
            parent_port_id,
            speed,
            route_string,
            topology_depth))
        {
            return false;
        }

        device = &xhci_controller.devices[slot_id - 1u];
    }

    if (device->addressed)  return true;

    if (!xhci_find_device_tt(device))                                       goto fail;
    if (!xhci_install_device_context(device))                               goto fail;
    if (!xhci_initialize_input_context(device))                             goto fail;
    if (!xhci_submit_address_device_command(device, &command_trb_address))  goto fail;

    command_submitted = true;

    match.type = XHCI_TRB_TYPE_COMMAND_COMPLETION;

    match.slot_id = slot_id;

    match.endpoint_id = 0;

    match.parameter = command_trb_address;

    match.match_type = true;
    match.match_slot_id = true;
    match.match_endpoint_id = false;
    match.match_parameter = true;

    for (i = 0; i < XHCI_ADDRESS_DEVICE_TIMEOUT; ++i)
    {
        xhci_drain_events();

        if (!xhci_event_queue_take_matching(&match, &event))
        {
            xhci_delay_1ms();
            continue;
        }

        /*
         * The matching Command Completion Event was received.
         * Check its completion code before trusting the output
         * device context or marking the device addressed.
         */
        if (event.completion_code != XHCI_COMPLETION_SUCCESS)
        {
            kprintf(
                "[ADDR CMD ERROR slot=%u cc=%u trb=%08x:%08x]",
                slot_id,
                event.completion_code,
                (uint32_t)(command_trb_address >> 32),
                (uint32_t)command_trb_address
            );

            goto fail;
        }

        device->address = xhci_get_device_address(device);

        if (device->address == 0)
        {
            kprintf("[ADDR zero device address slot=%u]", slot_id);
            goto fail;
        }

        device->addressed = true;

        return true;
    }

    /*
     * No matching Command Completion Event arrived.
     */
    command_timed_out = true;
    xhci_controller.address_timeout = true;

fail:

    device->addressed = false;
    device->configured = false;
    device->address = 0;

    if (!command_submitted)
    {
        if (xhci_controller.dma.dcbaa.address != 0)
        {
            uint64_t *dcbaa;

            dcbaa = (uint64_t *)xhci_controller.dma.dcbaa.address;

            dcbaa[slot_id] = 0;
        }

        xhci_zero(device, sizeof(*device)
        );

        return false;
    }

    /*
     * Do not disable the slot after a timeout: the Address
     * Device command may still be outstanding.
     */
    if (command_timed_out)  return false;

    /*
     * The command completed with an error, or another
     * post-submission validation failed. Attempt slot cleanup.
     */
    slot_released = xhci_disable_slot(slot_id);

    if (!slot_released)
    {
        kprintf("[ADDR recovery failed s=%u cr=%08x]", slot_id, (uint32_t)command_trb_address);
    }

    return false;
}

bool xhci_address_device(   // NOTE: used in usb_enumerate_device()
    uint8_t slot_id,
    uint8_t port_id,
    uint8_t speed
)
{
    if (port_id == 0 ||
        port_id > xhci_controller.max_ports)
        return false;

    if (speed == XHCI_PORT_SPEED_UNKNOWN)
        return false;

    return xhci_address_device_path(
        slot_id,
        port_id,
        0,
        0,
        speed
    );
}

static bool xhci_submit_enable_slot_command(
    uint64_t *command_trb_address
)
{
    uint8_t *ring;
    uint32_t index;
    uint32_t offset;
    uint32_t control;
    uint64_t address;

    if (command_trb_address == 0)
        return false;

    if (!xhci_command_ring_prepare(&index))
        return false;

    ring =
        (uint8_t *)
        xhci_controller.dma.command_ring.address;

    offset =
        index *
        XHCI_TRB_SIZE;

    *(volatile uint32_t *)(ring + offset + 0u) =
        0;

    *(volatile uint32_t *)(ring + offset + 4u) =
        0;

    *(volatile uint32_t *)(ring + offset + 8u) =
        0;

    control =
        (XHCI_TRB_TYPE_ENABLE_SLOT <<
         XHCI_TRB_TYPE_SHIFT) |
        (xhci_controller.dma.command_cycle &
         XHCI_TRB_CYCLE);

    __asm__ volatile("" ::: "memory");

    *(volatile uint32_t *)(ring + offset + 12u) =
        control;

    __asm__ volatile("" ::: "memory");

    address =
        (uint64_t)
        xhci_controller.dma.command_ring.physical +
        ((uint64_t)index *
         XHCI_TRB_SIZE);

    *command_trb_address =
        address;

    if (!xhci_command_ring_advance())
        return false;

    if (!xhci_range_valid(
        xhci_controller.dboff,
        sizeof(uint32_t)))
    {
        return false;
    }

    __asm__ volatile("" ::: "memory");

    *(volatile uint32_t *)(
        xhci_controller.mmio +
        xhci_controller.dboff
    ) = 0;

    return true;
}

static bool xhci_submit_disable_slot_command(
    uint8_t slot_id,
    uint64_t *command_trb_address
)
{
    uint8_t *ring;
    uint32_t index;
    uint32_t offset;
    uint32_t control;

    if (command_trb_address == 0)
        return false;

    if (slot_id == 0)
        return false;

    if (slot_id > xhci_controller.max_slots)
        return false;

    if (xhci_controller.dma.command_ring.address == 0)
        return false;

    if (!xhci_command_ring_prepare(&index))
        return false;

    ring =
        (uint8_t *)
        xhci_controller.dma.command_ring.address;

    offset =
        index *
        XHCI_TRB_SIZE;

    *(volatile uint32_t *)(ring + offset + 0u) =
        0;

    *(volatile uint32_t *)(ring + offset + 4u) =
        0;

    *(volatile uint32_t *)(ring + offset + 8u) =
        0;

    control =
        (XHCI_TRB_TYPE_DISABLE_SLOT <<
         XHCI_TRB_TYPE_SHIFT) |
        (((uint32_t)slot_id <<
         XHCI_ADDRESS_DEVICE_SLOT_SHIFT) &
         XHCI_ADDRESS_DEVICE_SLOT_MASK) |
        (xhci_controller.dma.command_cycle &
         XHCI_TRB_CYCLE);

    __asm__ volatile("" ::: "memory");

    *(volatile uint32_t *)(ring + offset + 12u) =
        control;

    __asm__ volatile("" ::: "memory");

    *command_trb_address =
        (uint64_t)
        xhci_controller.dma.command_ring.physical +
        ((uint64_t)index *
         XHCI_TRB_SIZE);

    if (!xhci_command_ring_advance())
        return false;

    if (!xhci_range_valid(
        xhci_controller.dboff,
        sizeof(uint32_t)))
    {
        return false;
    }

    __asm__ volatile("" ::: "memory");

    *(volatile uint32_t *)(
        xhci_controller.mmio +
        xhci_controller.dboff
    ) = 0;

    return true;
}

bool xhci_disable_slot(
    uint8_t slot_id
)
{
    XHCI_DEVICE *device;
    XHCI_EVENT event;
    XHCI_EVENT_MATCH match;
    uint64_t command_trb_address;
    uint32_t i;

    if (slot_id == 0)
        return false;

    if (slot_id > xhci_controller.max_slots)
        return false;

    if (xhci_controller.mmio == 0)
        return false;

    if (!xhci_controller.running)
        return false;

    device =
        &xhci_controller.devices[
            slot_id - 1u
        ];

    if (!device->allocated)
        return false;

    if (!xhci_submit_disable_slot_command(
        slot_id,
        &command_trb_address))
    {
        return false;
    }

    match.type =
        XHCI_TRB_TYPE_COMMAND_COMPLETION;

    match.slot_id =
        slot_id;

    match.endpoint_id = 0;

    match.parameter =
        command_trb_address;

    match.match_type = true;
    match.match_slot_id = true;
    match.match_endpoint_id = false;
    match.match_parameter = true;

    for (i = 0;
         i < XHCI_TIMEOUT;
         ++i)
    {
        xhci_drain_events();

        if (!xhci_event_queue_take_matching(
            &match,
            &event))
        {
            xhci_delay_1ms();
            continue;
        }

        if (event.completion_code !=
            XHCI_COMPLETION_SUCCESS)
        {
            return false;
        }

        xhci_zero(
            device,
            sizeof(*device)
        );

        if (xhci_controller.enabled_slot ==
            slot_id)
        {
            xhci_controller.enabled_slot = 0;
        }

        return true;
    }

    kprintf(
        "[DISABLE SLOT timeout s=%u cr=%08x]",
        slot_id,
        (uint32_t)command_trb_address
    );

    return false;
}

bool xhci_release_slot(
    uint8_t slot_id
)
{
    XHCI_DEVICE *device;

    if (slot_id == 0)
        return false;

    if (slot_id > xhci_controller.max_slots)
        return false;

    device =
        &xhci_controller.devices[
            slot_id - 1u
        ];

    if (!device->allocated)
        return true;

    if (!device->addressed)
        return false;

    return xhci_disable_slot(slot_id);
}

bool xhci_enable_slot(
    uint8_t *slot_id
)
{
    uint64_t command_trb_address;
    uint32_t i;
    XHCI_EVENT event;
    XHCI_EVENT_MATCH match;

    if (slot_id == 0)
    {
        kprintf("SLOT null\n");
        return false;
    }

    *slot_id = 0;

    if (xhci_controller.mmio == 0)
    {
        kprintf("SLOT mmio\n");
        return false;
    }

    if (!xhci_controller.running)
    {
        kprintf("SLOT stop\n");
        return false;
    }

    if (!xhci_submit_enable_slot_command(
        &command_trb_address))
    {
        kprintf("SLOT submit\n");
        return false;
    }

    match.type =
        XHCI_TRB_TYPE_COMMAND_COMPLETION;

    match.slot_id = 0;
    match.endpoint_id = 0;
    match.parameter = command_trb_address;

    match.match_type = true;
    match.match_slot_id = false;
    match.match_endpoint_id = false;
    match.match_parameter = true;

    for (i = 0;
         i < XHCI_TIMEOUT;
         ++i)
    {
        xhci_drain_events();

        if (xhci_event_queue_take_matching(
            &match,
            &event))
        {

            if (event.completion_code !=
                XHCI_COMPLETION_SUCCESS)
            {
                return false;
            }

            if (event.slot_id == 0)
                return false;

            if (event.slot_id >
                xhci_controller.max_slots)
                return false;

            if (xhci_controller.devices[
                event.slot_id - 1u
            ].allocated)
                return false;

            *slot_id =
                event.slot_id;

            xhci_controller.enabled_slot =
                event.slot_id;

            return true;
        }

        xhci_delay_1ms();
    }

    kprintf(
        "[SLOT timeout cr=%08x]",
        (uint32_t)command_trb_address
    );

    return false;
}

static bool xhci_initialize_event_ring(void)
{
    uint8_t *erst;
    uint32_t runtime_base;
    uint32_t interrupter_base;
    uint64_t event_ring_address;
    uint64_t erst_address;
    uint32_t iman;


    event_ring_address = (uint64_t)xhci_controller.dma.event_ring.physical;

    erst_address = (uint64_t)xhci_controller.dma.erst.physical;

    // ERST entry 0: +0x00 = segment base address; +0x08 = segment size in TRBs; +0x0C = reserved
    erst =
        (uint8_t *)
        xhci_controller.dma.erst.address;

    *(uint32_t *)(erst + 0u) =
        (uint32_t)event_ring_address;

    *(uint32_t *)(erst + 4u) = 0;

    *(uint32_t *)(erst + 8u) =
        XHCI_EVENT_RING_TRBS;

    *(uint32_t *)(erst + 12u) = 0;


    // Runtime register base.
    runtime_base =
        xhci_controller.rtsoff;

    interrupter_base =
        runtime_base +
        XHCI_RUNTIME_INTERRUPTER_BASE +
        (XHCI_PRIMARY_INTERRUPTER *
         XHCI_RUNTIME_INTERRUPTER_SIZE);

    // Make sure the complete interrupter register set fits inside the mapped BAR.
    if (!xhci_range_valid(
        interrupter_base,
        XHCI_RUNTIME_INTERRUPTER_SIZE))
    {
        return false;
    }

    // Disable the interrupter while configuring it. Also clear a stale pending bit using W1C.
    iman =
        XHCI_IMAN_IP;

    if (!xhci_write32_checked(
        interrupter_base +
        XHCI_INTR_IMAN,
        iman))
    {
        return false;
    }

    // No interrupt moderation for the first implementation.
    if (!xhci_write32_checked(
        interrupter_base +
        XHCI_INTR_IMOD,
        0))
    {
        return false;
    }

    // One event ring segment.
    if (!xhci_write32_checked(
        interrupter_base +
        XHCI_INTR_ERSTSZ,
        XHCI_EVENT_RING_SEGMENTS))
    {
        return false;
    }

    // Program ERSTBA.
    if (!xhci_write64(
        interrupter_base +
        XHCI_INTR_ERSTBA,
        erst_address))
    {
        return false;
    }

    // Event Ring Dequeue Pointer starts at the beginning of the event ring.
    if (!xhci_write64(
        interrupter_base +
        XHCI_INTR_ERDP,
        (event_ring_address &
        XHCI_ERDP_PTR_MASK) |
        XHCI_ERDP_EHB
    ))
    {
        return false;
    }

    // Enable the interrupter.
    if (!xhci_write32_checked(
        interrupter_base +
        XHCI_INTR_IMAN,
        XHCI_IMAN_IE))
    {
        return false;
    }

    return true;
}

static uint32_t xhci_event_ring_offset(void)
{
    return
    xhci_controller.dma.event_ring_dequeue *
    XHCI_TRB_SIZE;
}

static uint8_t *xhci_event_ring_trb(void)
{
    return
    (uint8_t *)
    xhci_controller.dma.event_ring.address +
    xhci_event_ring_offset();
}

static uint8_t xhci_event_type(
    uint32_t control
)
{
    return (uint8_t)(
        (control &
        XHCI_EVENT_TYPE_MASK) >>
        XHCI_EVENT_TYPE_SHIFT
    );
}

static uint8_t xhci_event_slot_id(
    uint32_t control
)
{
    return (uint8_t)(
        (control &
        XHCI_EVENT_SLOT_ID_MASK) >>
        XHCI_EVENT_SLOT_ID_SHIFT
    );
}

static uint8_t xhci_event_port_id(
    uint32_t parameter
)
{
    return (uint8_t)(
        (parameter &
        XHCI_EVENT_PORT_ID_MASK) >>
        XHCI_EVENT_PORT_ID_SHIFT
    );
}

static void xhci_event_ring_advance(void)
{
    ++xhci_controller.dma.event_ring_dequeue;

    if (xhci_controller.dma.event_ring_dequeue >=
        XHCI_EVENT_RING_TRBS)
    {
        xhci_controller.dma.event_ring_dequeue = 0;
        xhci_controller.dma.event_cycle ^= 1u;
    }
}

//BEGIN xhci_poll_event
static bool xhci_event_queue_push(
    const XHCI_EVENT *event
)
{
    XHCI_EVENT_QUEUE *queue;

    if (event == 0)
        return false;

    queue =
        &xhci_controller.dma.event_queue;

    if (queue->count >= XHCI_EVENT_QUEUE_SIZE)
    {
        kprintf("[EVENT Q FULL]");
        return false;
    }

    queue->events[queue->write] =
        *event;

    queue->write =
        (queue->write + 1u) %
        XHCI_EVENT_QUEUE_SIZE;

    ++queue->count;

    return true;
}

static bool xhci_event_queue_remove_at(
    uint32_t offset,
    XHCI_EVENT *event
)
{
    XHCI_EVENT_QUEUE *queue;
    uint32_t i;
    uint32_t index;
    uint32_t next;

    if (event == 0)
        return false;

    queue =
        &xhci_controller.dma.event_queue;

    if (offset >= queue->count)
        return false;

    index =
        (queue->read + offset) %
        XHCI_EVENT_QUEUE_SIZE;

    *event =
        queue->events[index];

    for (i = offset;
         i + 1u < queue->count;
         ++i)
    {
        index =
            (queue->read + i) %
            XHCI_EVENT_QUEUE_SIZE;

        next =
            (queue->read + i + 1u) %
            XHCI_EVENT_QUEUE_SIZE;

        queue->events[index] =
            queue->events[next];
    }

    queue->write =
        (queue->write +
         XHCI_EVENT_QUEUE_SIZE - 1u) %
        XHCI_EVENT_QUEUE_SIZE;

    --queue->count;

    return true;
}

static bool xhci_event_matches(
    const XHCI_EVENT *event,
    const XHCI_EVENT_MATCH *match
)
{
    uint64_t event_parameter;
    uint64_t match_parameter;

    if (event == 0)
        return false;

    if (match == 0)
        return false;

    if (match->match_type &&
        event->type != match->type)
    {
        return false;
    }

    if (match->match_slot_id &&
        event->slot_id != match->slot_id)
    {
        return false;
    }

    if (match->match_endpoint_id &&
        event->endpoint_id != match->endpoint_id)
    {
        return false;
    }

    if (match->match_parameter)
    {
        event_parameter =
            event->parameter;

        match_parameter =
            match->parameter;

        if (event->type ==
            XHCI_TRB_TYPE_TRANSFER_EVENT)
        {
            event_parameter &= ~0x0Full;
            match_parameter &= ~0x0Full;
        }

        if (event_parameter !=
            match_parameter)
        {
            return false;
        }
    }

    return true;
}

static bool xhci_event_queue_take_matching(
    const XHCI_EVENT_MATCH *match,
    XHCI_EVENT *event
)
{
    XHCI_EVENT_QUEUE *queue;
    uint32_t i;
    uint32_t index;

    if (match == 0)
        return false;

    if (event == 0)
        return false;

    queue =
        &xhci_controller.dma.event_queue;

    for (i = 0;
         i < queue->count;
         ++i)
    {
        index =
            (queue->read + i) %
            XHCI_EVENT_QUEUE_SIZE;

        if (xhci_event_matches(
            &queue->events[index],
            match))
        {
            return xhci_event_queue_remove_at(
                i,
                event
            );
        }
    }

    return false;
}

// NOTE: the only hardware Event Ring consumer!
static bool xhci_collect_event(void)
{
    XHCI_EVENT event;
    uint8_t *trb;
    uint32_t parameter_low;
    uint32_t parameter_high;
    uint32_t status;
    uint32_t control;
    uint8_t cycle;
    uint32_t runtime_base;
    uint32_t interrupter_base;
    uint64_t erdp;

    if (xhci_controller.dma.event_ring.address == 0)                        return false;
    if (xhci_controller.dma.event_ring.physical == 0)                       return false;
    if (xhci_controller.dma.event_ring_dequeue >= XHCI_EVENT_RING_TRBS)     return false;
    if (xhci_controller.dma.event_cycle > 1u)                               return false;

    trb = xhci_event_ring_trb();

    if (trb == 0)   return false;

    control = *(volatile uint32_t *)(trb + 12u);

    cycle = (uint8_t)(control & XHCI_TRB_CYCLE);

    if (cycle != xhci_controller.dma.event_cycle)   return false;

    __asm__ volatile("" ::: "memory");

    parameter_low = *(volatile uint32_t *)(trb + 0u);
    parameter_high = *(volatile uint32_t *)(trb + 4u);
    status = *(volatile uint32_t *)(trb + 8u);

    event.type = xhci_event_type(control);
    event.slot_id = xhci_event_slot_id(control);
    event.endpoint_id = (uint8_t)((control >> 16) & 0x1Fu);
    event.transfer_length = status & 0x00FFFFFFu;
    event.port_id = xhci_event_port_id(parameter_low);
    event.completion_code = (uint8_t)(status >> 24);
    event.parameter = ((uint64_t)parameter_high << 32) | parameter_low;
    event.status = status;
    event.control = control;

    if (!xhci_event_queue_push(&event)) return false;

    xhci_event_ring_advance();

    runtime_base = xhci_controller.rtsoff;

    interrupter_base = runtime_base + XHCI_RUNTIME_INTERRUPTER_BASE + (XHCI_PRIMARY_INTERRUPTER * XHCI_RUNTIME_INTERRUPTER_SIZE);

    if (!xhci_range_valid(interrupter_base + XHCI_INTR_ERDP, sizeof(uint64_t))) return false;

    erdp = (uint64_t)xhci_controller.dma.event_ring.physical + ((uint64_t)xhci_controller.dma.event_ring_dequeue * XHCI_TRB_SIZE);

    return xhci_write64(interrupter_base + XHCI_INTR_ERDP, (erdp & XHCI_ERDP_PTR_MASK) | XHCI_ERDP_EHB);
}

static void xhci_drain_events(void) // 🧛
{
    while (xhci_collect_event());
}

bool xhci_poll_event(
    XHCI_EVENT *event
)
{
    if (event == 0)
        return false;

    if (xhci_controller.mmio == 0)
        return false;

    if (!xhci_controller.running)
        return false;

    xhci_drain_events();

    if (xhci_event_queue_remove_at(
        0,
        event))
    {
        return true;
    }

    return false;
}
//END xhci_poll_event

static bool xhci_program_controller(void)
{
    uint32_t config;
    uint64_t dcbaa_address;
    uint64_t command_ring_address;

    // CONFIG: Enable all controller-supported device slots. TODO Later we can choose a smaller value if desired.
    config =
        xhci_controller.max_slots;

    config &=
        XHCI_CONFIG_MAX_SLOTS_MASK;

    if (!xhci_write32_checked(
        xhci_controller.cap_length +
        XHCI_OP_CONFIG,
        config))
    {
        return false;
    }

    // DCBAAP.
    dcbaa_address =
        (uint64_t)
        xhci_controller.dma.dcbaa.physical;

    if (!xhci_write64(
        xhci_controller.cap_length +
        XHCI_OP_DCBAAP,
        dcbaa_address))
    {
        return false;
    }

    // CRCR. Pointer is 64-byte aligned. RCS starts at 1.
    command_ring_address =
        (uint64_t)
        xhci_controller.dma.command_ring.physical;

    command_ring_address &=
        XHCI_CRCR_PTR_MASK;

    command_ring_address |=
        XHCI_CRCR_RCS;

    if (!xhci_write64(
        xhci_controller.cap_length +
        XHCI_OP_CRCR,
        command_ring_address))
    {
        return false;
    }


    return true;
}

static bool xhci_start(void)
{
    uint32_t command;

    // Controller must be halted before RUN is asserted.
    if (!xhci_wait_halted(true))
        return false;


    if (!xhci_wait_cnr_clear())
        return false;


    if (!xhci_read32_checked(
        xhci_controller.cap_length +
        XHCI_OP_USBCMD,
        &command))
    {
        return false;
    }

    // Enable event interrupts and RUN.
    command |= XHCI_USBCMD_INTE;
    command |= XHCI_USBCMD_RUN;


    if (!xhci_write32_checked(
        xhci_controller.cap_length +
        XHCI_OP_USBCMD,
        command))
    {
        return false;
    }


    /*
     * Wait for HCH to clear.
     */
    if (!xhci_wait_halted(false))
        return false;


    xhci_controller.running = true;

    return true;
}

static bool xhci_claim_ownership(void)
{
    uint32_t hcc, offset, value, next, ctlsts, i, steps;
    uint8_t os_owned, bios_owned;

    if (!xhci_read32_checked(XHCI_CAP_HCCPARAMS1, &hcc))
        return false;

    offset = ((hcc & XHCI_HCCPARAMS1_XECP_MASK) >> XHCI_HCCPARAMS1_XECP_SHIFT) * 4u;
    steps = 0;

    while (offset != 0)
    {
        if (++steps > (xhci_controller.mmio_size / 4u))
            return false;

        if (!xhci_range_valid(offset, 8u) || !xhci_read32_checked(offset, &value))
            return false;

        if ((value & XHCI_EXT_CAP_ID_MASK) == XHCI_EXT_CAP_LEGACY_SUPPORT)
        {
            if (!xhci_read8_checked(offset + 3u, &os_owned))
                return false;

            os_owned |= 0x01u;

            if (!xhci_write8_checked(offset + 3u, os_owned))
                return false;

            for (i = 0; i < XHCI_OWNERSHIP_TIMEOUT_MS; ++i)
            {
                if (!xhci_read8_checked(offset + 2u, &bios_owned) || !xhci_read8_checked(offset + 3u, &os_owned))
                    return false;

                if ((bios_owned & 0x01u) == 0)
                    break;

                xhci_delay_1ms();
            }

            if (!xhci_read32_checked(offset + XHCI_LEGACY_CTLSTS_OFFSET, &ctlsts))
                return false;

            ctlsts &= XHCI_LEGACY_DISABLE_SMI;
            ctlsts |= XHCI_LEGACY_SMI_EVENTS;

            if (!xhci_write32_checked(offset + XHCI_LEGACY_CTLSTS_OFFSET, ctlsts))
                return false;

            if (!xhci_read8_checked(offset + 2u, &bios_owned) || !xhci_read8_checked(offset + 3u, &os_owned))
                return false;

            if ((bios_owned & 0x01u) != 0)
            {
                bios_owned &= (uint8_t)~0x01u;

                if (!xhci_write8_checked(offset + 2u, bios_owned))
                    return false;

                for (i = 0; i < 10u; ++i)
                {
                    if (!xhci_read8_checked(offset + 2u, &bios_owned) || !xhci_read8_checked(offset + 3u, &os_owned))
                        return false;

                    if ((bios_owned & 0x01u) == 0)
                        break;

                    xhci_delay_1ms();
                }
            }

            if (!xhci_read8_checked(offset + 2u, &bios_owned) || !xhci_read8_checked(offset + 3u, &os_owned))
                return false;

            if ((bios_owned & 0x01u) != 0 || (os_owned & 0x01u) == 0)
                return false;

            return true;
        }

        next = (value & XHCI_EXT_CAP_NEXT_MASK) >> XHCI_EXT_CAP_NEXT_SHIFT;

        if (next == 0)
            break;

        if (next > ((UINT32_MAX - offset) / 4u))
            return false;

        offset += next * 4u;
    }

    return true;
}

static bool xhci_power_ports(void)
{
    uint32_t port_id;
    uint32_t offset;
    uint32_t status;
    uint32_t value;
    uint32_t i;
    bool power_changed;

    if ((xhci_controller.hcc_params & XHCI_HCCPARAMS1_PPC) == 0)
        return true;

    power_changed = false;

    for (port_id = 1; port_id <= xhci_controller.max_ports; ++port_id)
    {
        offset = xhci_portsc_offset((uint8_t)port_id);

        if (!xhci_read32_checked(offset, &status))
            return false;

        if ((status & XHCI_PORTSC_PP) != 0)
            continue;

        value = status & XHCI_PORTSC_RW_MASK;
        value |= XHCI_PORTSC_PP;

        if (!xhci_write32_checked(offset, value))
            return false;

        power_changed = true;
    }

    if (power_changed)
    {
        for (i = 0; i < XHCI_PORT_POWER_DELAY_LOOPS; ++i)
            xhci_delay_1ms();
    }

    return true;
}

static bool xhci_parse_supported_protocols(void)
{
    uint32_t hcc;
    uint32_t offset;
    uint32_t header;
    uint32_t protocol;
    uint32_t ports;
    uint32_t next;
    uint32_t port_offset;
    uint32_t port_count;
    uint32_t port_id;
    uint32_t steps;
    uint32_t major;

    if (!xhci_read32_checked(XHCI_CAP_HCCPARAMS1, &hcc))
        return false;

    offset = ((hcc & XHCI_HCCPARAMS1_XECP_MASK) >>
              XHCI_HCCPARAMS1_XECP_SHIFT) * 4u;

    steps = 0;

    while (offset != 0)
    {
        if (++steps > (xhci_controller.mmio_size / 4u))
            return false;

        if (!xhci_range_valid(offset, 16u))
            return false;

        if (!xhci_read32_checked(offset, &header))
            return false;

        if ((header & XHCI_EXT_CAP_ID_MASK) ==
            XHCI_EXT_CAP_SUPPORTED_PROTOCOL)
        {
            if (!xhci_read32_checked(offset + 8u, &protocol))
                return false;

            if (!xhci_read32_checked(offset + 12u, &ports))
                return false;

            major = protocol & 0xFFu;
            port_offset = ports & 0xFFu;
            port_count = (ports >> 8) & 0xFFu;

            if (port_offset != 0 && port_count != 0)
            {
                if (port_offset + port_count - 1u >
                    xhci_controller.max_ports)
                    return false;

                for (port_id = port_offset;
                     port_id < port_offset + port_count;
                     ++port_id)
                {
                    xhci_controller.port_protocol[port_id] =
                        major >= 3u ?
                        XHCI_PORT_PROTOCOL_USB3 :
                        XHCI_PORT_PROTOCOL_USB2;
                }
            }
        }

        next = (header & XHCI_EXT_CAP_NEXT_MASK) >>
               XHCI_EXT_CAP_NEXT_SHIFT;

        if (next == 0)
            break;

        if (next > ((UINT32_MAX - offset) / 4u))
            return false;

        offset += next * 4u;
    }

    return true;
}

bool xhci_init(     // NOTE: used in usb_init()
    const PCI_DEVICE *pci,
    PCI_MMIO_MAP map,
    PCI_MMIO_UNMAP unmap
)
{
    const PCI_BAR *bar;

    uint32_t hcsparams1;
    uint32_t hcsparams2;
    uint32_t hccparams1;
    uint32_t pagesize;

    uint32_t mmio_size;
    uint32_t cap_length;

    uint16_t hci_version;


    if (pci == 0)
    {
        kprintf("xhci_init: ERROR 00 !\n");
        return false;
    }

    if (map == 0)
    {
        kprintf("xhci_init: ERROR 01 !\n");
        return false;
    }

    if (unmap == 0)
    {
        kprintf("xhci_init: ERROR 02 !\n");
        return false;
    }

    if (xhci_controller.mmio != 0)
    {
        kprintf("xhci_init: ERROR 03 !\n");
        return false;
    }


    if (pci->class_code != PCI_CLASS_SERIAL_BUS)
    {
        kprintf("xhci_init: ERROR 04 !\n");
        return false;
    }

    if (pci->subclass != PCI_SUBCLASS_USB)
    {
        kprintf("xhci_init: ERROR 05 !\n");
        return false;
    }

    if (pci->prog_if != PCI_PROGIF_XHCI)
    {
        kprintf("xhci_init: ERROR 06 !\n");
        return false;
    }

    // xHCI uses an MMIO BAR. BAR 0 is expected here for the current PCI abstraction.
    bar = pci_get_bar(pci, 0);

    if (bar == NULL)
    {
        kprintf("xHCI BAR0 MISSING\n");
        return false;
    }

    if (!pci_bar_is_usable(bar))
    {
        kprintf("xhci_init: ERROR 07 !\n");
        return false;
    }

    if (bar->is_io)
    {
        kprintf("xhci_init: ERROR 08 !\n");
        return false;
    }

    // This kernel currently uses 32-bit physical addresses.
    if (bar->base > 0xFFFFFFFFull)
    {
        kprintf("xhci_init: ERROR 09 !\n");
        return false;
    }
    if (bar->size > 0xFFFFFFFFull)
    {
        kprintf("xhci_init: ERROR 0A !\n");
        return false;
    }


    mmio_size = (uint32_t)bar->size;

    // Need enough space for: capabilities, operational registers, runtime interrupter 0
    if (mmio_size < 0x100u)
    {
        kprintf("xhci_init: ERROR 0B !\n");
        return false;
    }

    // Clear controller state.
    xhci_zero(&xhci_controller, sizeof(xhci_controller));


    xhci_controller.address_timeout = false;
    xhci_controller.transfer_timeout = false;


    xhci_controller.pci = pci;
    xhci_controller.mmio_size = mmio_size;


    // Enable PCI MMIO and bus mastering before touching the controller's MMIO/DMA interface.
    pci_enable_memory(pci);
    pci_enable_bus_master(pci);

    // Map xHCI MMIO.
    xhci_controller.mmio = (volatile uint8_t *)map(bar->base, mmio_size);

    if (xhci_controller.mmio == 0)  //return false;   // TODO : If mapping fails; return immediately, leaving PCI bus mastering enabled. BUG
    {
        kprintf("xhci_init: ERROR 0C !\n");
        return false;
    }

    xhci_controller.unmap = unmap;


    //  Read capability registers.
    if (!xhci_range_valid(
        XHCI_CAP_CAPLENGTH,
        0x1Cu))
    {
        kprintf("xhci_init: ERROR 0D !\n");
        goto fail;
    }


    xhci_controller.cap_length = xhci_controller.mmio[XHCI_CAP_CAPLENGTH];


    cap_length = xhci_controller.cap_length;

    // CAPLENGTH is the offset to the Operational registers. It must be large enough to contain the capability register block we use.
    if (cap_length < 0x1Cu)
    {
        kprintf("xhci_init: ERROR 0E !\n");
        goto fail;
    }

    if (cap_length >= mmio_size)
    {
        kprintf("xhci_init: ERROR 0F !\n");
        goto fail;
    }


    if (!xhci_read16_checked(
        XHCI_CAP_HCIVERSION,
        &hci_version))
    {
        kprintf("xhci_init: ERROR 10 !\n");
        goto fail;
    }

    xhci_controller.hci_version = hci_version;


    if (!xhci_read32_checked(
        XHCI_CAP_HCSPARAMS1,
        &hcsparams1))
    {
        kprintf("xhci_init: ERROR 11 !\n");
        goto fail;
    }


    if (!xhci_read32_checked(
        XHCI_CAP_HCSPARAMS2,
        &hcsparams2))
    {
        kprintf("xhci_init: ERROR 12 !\n");
        goto fail;
    }


    if (!xhci_read32_checked(
        XHCI_CAP_HCCPARAMS1,
        &hccparams1))
    {
        kprintf("xhci_init: ERROR 13 !\n");
        goto fail;
    }


    xhci_controller.hcs_params2 = hcsparams2;
    xhci_controller.hcc_params = hccparams1;


    // HCSParams1.
    xhci_controller.max_slots = (uint8_t)(hcsparams1 & XHCI_HCSPARAMS1_MAX_SLOTS_MASK);
    if (xhci_controller.max_slots > XHCI_MAX_DEVICE_SLOTS)  xhci_controller.max_slots = XHCI_MAX_DEVICE_SLOTS;  // reject > 16 slots

    xhci_controller.max_interrupters = (uint16_t)((hcsparams1 >> XHCI_HCSPARAMS1_MAX_INTR_SHIFT) & XHCI_HCSPARAMS1_MAX_INTR_MASK);
    xhci_controller.max_ports = (uint8_t)((hcsparams1 >> XHCI_HCSPARAMS1_MAX_PORTS_SHIFT) & XHCI_HCSPARAMS1_MAX_PORTS_MASK);


    // Sanity checks.
    if (xhci_controller.max_slots == 0)
    {
        kprintf("xhci_init: ERROR 14 !\n");
        goto fail;
    }

    if (xhci_controller.max_interrupters == 0)
    {
        kprintf("xhci_init: ERROR 15 !\n");
        goto fail;
    }


    // HCCPARAMS1.CSZ: 0 = 32-byte contexts, 1 = 64-byte contexts
    if ((hccparams1 & XHCI_HCCPARAMS1_CSZ) != 0)
    {
        xhci_controller.context_size = XHCI_CONTEXT_SIZE_64;
    }
    else
    {
        xhci_controller.context_size = XHCI_CONTEXT_SIZE_32;
    }


    // Scratchpad count.
    xhci_controller.max_scratchpads = xhci_get_scratchpad_count(hcsparams2);


    // xHCI page size.
    if (!xhci_read32_checked(
        cap_length +
        XHCI_OP_PAGESIZE,
        &pagesize))
    {
        kprintf("xhci_init: ERROR 16 !\n");
        goto fail;
    }


    if (!xhci_select_page_size(
        pagesize,
        &xhci_controller.page_size))
    {
        kprintf("xhci_init: ERROR 17 !\n");
        goto fail;
    }


    // xHCI PAGESIZE must be a page size that our DMA allocator can provide.
    // The current allocator works with power-of-two alignments, which this page size is.
    if ((xhci_controller.page_size & (xhci_controller.page_size - 1u)) != 0)
    {
        kprintf("xhci_init: ERROR 18 !\n");
        goto fail;
    }


    // DBOFF / RTSOFF
    if (!xhci_read32_checked(
        XHCI_CAP_DBOFF,
        &xhci_controller.dboff))
    {
        kprintf("xhci_init: ERROR 19 !\n");
        goto fail;
    }


    if (!xhci_read32_checked(
        XHCI_CAP_RTSOFF,
        &xhci_controller.rtsoff))
    {
        kprintf("xhci_init: ERROR 1A !\n");
        goto fail;
    }


    xhci_controller.dboff &= ~0x3u;

    xhci_controller.rtsoff &= ~0x1Fu;


    // Validate runtime register set for interrupter 0.
    if (xhci_controller.rtsoff >= mmio_size)
    {
        kprintf("xhci_init: ERROR 1B !\n");
        goto fail;
    }


    if (!xhci_range_valid(
        xhci_controller.rtsoff +
        XHCI_RUNTIME_INTERRUPTER_BASE,
        XHCI_RUNTIME_INTERRUPTER_SIZE))
    {
        kprintf("xhci_init: ERROR 1C !\n");
        goto fail;
    }


    // Validate operational registers.
    if (!xhci_range_valid(
        cap_length,
        XHCI_OP_CONFIG + sizeof(uint32_t)))
    {
        kprintf("xhci_init: ERROR 1D !\n");
        goto fail;
    }


    if (!xhci_claim_ownership())
    {
        kprintf("xhci_init: ERROR 1E !\n");
        goto fail;
    }


    //NEW
    if (!xhci_parse_supported_protocols())
    {
        kprintf("xhci_init: !xhci_parse_supported_protocols !\n");
        goto fail;
    }



    // Controller reset.
    if (!xhci_reset())
    {
        kprintf("xhci_init: ERROR 1F !\n");
        goto fail;
    }

    // After reset, operational registers can be programmed.


    // full power!
    if (!xhci_power_ports())
    {
        kprintf("xhci_init: !xhci_power_ports() !\n");
        goto fail;
    }


    // DMA
    if (!xhci_init_dma())
    {
        kprintf("xhci_init: ERROR 20 !\n");
        goto fail;
    }


    // Command ring Link TRB.
    if (!xhci_initialize_command_ring())
    {
        kprintf("xhci_init: ERROR 21 !\n");
        goto fail;
    }


    // Event ring + ERST + interrupter.
    if (!xhci_initialize_event_ring())
    {
        kprintf("xhci_init: ERROR 22 !\n");
        goto fail;
    }


    // CONFIG + DCBAAP + CRCR.
    if (!xhci_program_controller())
    {
        kprintf("xhci_init: ERROR 23 !\n");
        goto fail;
    }


    // Everything required for controller startup has now been configured. Only now may RUN be asserted.
    if (!xhci_start())
    {
        kprintf("xhci_init: ERROR 24 !\n");
        goto fail;
    }


    //HACK for intel; Delay to help slow intel machines to settle... ~100ms     //BUG does this add +12 sec boot-up time? xD TODO finetune.
    for (uint32_t settle = 0; settle < 120u; ++settle)
        xhci_delay_1ms();


    //kprintf("%d\n", sizeof(xhci_controllers));

    xhci_controller.dma.initialized = true;

    return true;


fail:
/*
TODO Some failures can happen before all the register offsets have been validated. We must not blindly call a shutdown routine that assumes those offsets are safe.
I would make staged initialization cleanup the next dedicated patch. It needs to track which initialization stages succeeded and only access registers that have been validated.
*/

    if (xhci_controller.mmio != 0)
    {
        if (!xhci_shutdown())
        {
            kprintf("xHCI init: cleanup FAILED\n");
            return false;
        }
    }

    xhci_controller.running = false;

    return false;

}

// TODO: does not release any of the controller's DMA allocations. DMA currently is a monotonic allocator.
bool xhci_shutdown(void)
{
    uint32_t command;
    uint32_t runtime_base;
    uint32_t interrupter_base;

    if (xhci_controller.mmio == 0)  return true;

    runtime_base = xhci_controller.rtsoff;

    interrupter_base = runtime_base + XHCI_RUNTIME_INTERRUPTER_BASE;

    if (xhci_range_valid(interrupter_base + XHCI_INTR_IMAN, sizeof(uint32_t)))
    {

        uint32_t iman;

        if (!xhci_read32_checked(
            interrupter_base +
            XHCI_INTR_IMAN,
            &iman))
        {
            kprintf("xHCI shutdown: IMAN read failed\n");
            return false;
        }

        iman &= ~XHCI_IMAN_IE;

        // IP is RW1C, so writing 1 clears it.
        iman |= XHCI_IMAN_IP;

        if (!xhci_write32_checked(
            interrupter_base +
            XHCI_INTR_IMAN,
            iman))
        {
            kprintf("xHCI shutdown: IMAN write failed\n");
            return false;
        }
    }

    if (!xhci_read32_checked(
        xhci_controller.cap_length +
        XHCI_OP_USBCMD,
        &command))
    {
        kprintf("xHCI shutdown: USBCMD read failed\n");
        return false;
    }

    command &= ~XHCI_USBCMD_INTE;

    command &= ~XHCI_USBCMD_RUN;

    if (!xhci_write32_checked(
        xhci_controller.cap_length +
        XHCI_OP_USBCMD,
        command))
    {
        kprintf("xHCI shutdown: USBCMD write failed\n");
        return false;
    }

    if (!xhci_wait_halted(true))
    {
        kprintf("xHCI shutdown: controller did not halt\n");
        return false;
    }

    // HCH=1 means the xHC has completed its pending/pipelined transactions and entered the halted state. Now prevent this PCI function from initiating DMA.
    if (xhci_controller.pci != 0)
    {
        pci_disable_bus_master(
            xhci_controller.pci
        );
    }

    xhci_controller.running = false;


    if (xhci_controller.unmap != 0)
    {
        xhci_controller.unmap((void *)xhci_controller.mmio, xhci_controller.mmio_size);
    }

    xhci_controller.mmio = 0;
    xhci_controller.mmio_size = 0;
    xhci_controller.pci = 0;
    xhci_controller.unmap = 0;

    return true;
}

bool xhci_get_port(
    uint8_t port_id,
    XHCI_PORT_STATE *state
)
{
    uint32_t status;
    uint32_t offset;

    if (state == 0)
        return false;

    if (xhci_controller.mmio == 0)
        return false;

    if (port_id == 0)
        return false;

    if (port_id > xhci_controller.max_ports)
        return false;

    offset =
    xhci_portsc_offset(port_id);

    if (!xhci_read32_checked(
        offset,
        &status))
    {
        return false;
    }

    xhci_update_port_state(
        port_id,
        status,
        state
    );

    return true;
}

static bool xhci_parse_device_descriptor(
    const uint8_t *source,
    uint8_t length,
    XHCI_USB_DEVICE_DESCRIPTOR *descriptor
)
{
    if (source == 0)        return false;
    if (descriptor == 0)    return false;
    if (length < 18u)       return false;
    if (source[0] < 18u)    return false;
    if (source[1] != 1u)    return false;

    descriptor->bLength = source[0];
    descriptor->bDescriptorType = source[1];
    descriptor->bcdUSB = (uint16_t)source[2] | ((uint16_t)source[3] << 8);
    descriptor->bDeviceClass = source[4];
    descriptor->bDeviceSubClass = source[5];
    descriptor->bDeviceProtocol = source[6];
    descriptor->bMaxPacketSize0 = source[7];
    descriptor->idVendor = (uint16_t)source[8] | ((uint16_t)source[9] << 8);
    descriptor->idProduct = (uint16_t)source[10] | ((uint16_t)source[11] << 8);
    descriptor->bcdDevice = (uint16_t)source[12] | ((uint16_t)source[13] << 8);
    descriptor->iManufacturer = source[14];
    descriptor->iProduct = source[15];
    descriptor->iSerialNumber = source[16];
    descriptor->bNumConfigurations = source[17];

    return true;
}

static bool xhci_parse_device_identity(
    const XHCI_USB_DEVICE_DESCRIPTOR *descriptor,
    XHCI_DEVICE_IDENTITY *identity
)
{
    if (descriptor == 0)  return false;
    if (identity == 0)    return false;

    identity->vendor_id = descriptor->idVendor;
    identity->product_id = descriptor->idProduct;
    identity->usb_version = descriptor->bcdUSB;
    identity->device_version = descriptor->bcdDevice;
    identity->device_class = descriptor->bDeviceClass;
    identity->device_subclass = descriptor->bDeviceSubClass;
    identity->device_protocol = descriptor->bDeviceProtocol;
    identity->max_packet_size0 = descriptor->bMaxPacketSize0;
    identity->manufacturer_string = descriptor->iManufacturer;
    identity->product_string = descriptor->iProduct;
    identity->serial_string = descriptor->iSerialNumber;
    identity->configuration_count = descriptor->bNumConfigurations;

    return true;
}

static bool xhci_submit_get_device_descriptor_full(
    XHCI_DEVICE *device,
    uint64_t *status_trb_address
)
{
    return xhci_submit_get_descriptor(
        device,
        1u,
        0u,
        18u,
        status_trb_address
    );
}

static uint16_t xhci_decode_ep0_max_packet_size(
    uint8_t speed,
    uint8_t descriptor_value
)
{
    if (speed == XHCI_PORT_SPEED_SUPER ||
        speed == XHCI_PORT_SPEED_SUPER_PLUS)
    {
        if (descriptor_value >= 16u)
            return 0;

        return (uint16_t)(1u << descriptor_value);
    }

    if (descriptor_value == 0)
        return 0;

    return descriptor_value;
}

bool xhci_get_device_descriptor(    // NOTE: used in usb_enumerate_device()
    uint8_t slot_id,
    uint8_t *descriptor,
    uint8_t length
)
{
    XHCI_DEVICE *device;
    XHCI_USB_DEVICE_DESCRIPTOR parsed;
    XHCI_DEVICE_IDENTITY identity;

    uint64_t status_trb_address;
    uint64_t command_trb_address;

    uint8_t *source;
    uint8_t first_packet_size;
    uint16_t actual_packet_size;

    uint32_t i;

    if (slot_id == 0)
    {
        kprintf("[DESC slot_id == 0!]");
        return false;
    }

    if (slot_id > xhci_controller.max_slots)
    {
        kprintf("[DESC slot_id > xhci_controller.max_slots!]");
        return false;
    }

    if (descriptor == 0)
    {
        kprintf("[DESC descriptor == 0!]");
        return false;
    }

    if (length < 18u)
    {
        kprintf("[DESC length < 18u!]");
        return false;
    }

    if (xhci_controller.mmio == 0)
    {
        kprintf("[DESC xhci_controller.mmio == 0!]");
        return false;
    }

    if (!xhci_controller.running)
    {
        kprintf("[DESC !xhci_controller.running!]");
        return false;
    }

    device = &xhci_controller.devices[slot_id - 1u];

    if (!device->allocated)
    {
        kprintf("[DESC !device->allocated!]");
        return false;
    }

    if (!device->addressed)
    {
        kprintf("[DESC !device->addressed!]");
        return false;
    }

    if (!xhci_submit_get_device_descriptor(
        device,
        &status_trb_address))
    {
        kprintf(
            "[DESC%u SUB8!]",
            slot_id
        );

        return false;
    }

    if (!xhci_wait_device_descriptor(
        device,
        status_trb_address))
    {
        kprintf(
            "[DESC%u WAIT8!]",
            slot_id
        );

        return false;
    }

    source = (uint8_t *)device->descriptor_buffer.address;

    if (source == 0)
    {
        kprintf(
            "[DESC%u BUFFER0!]",
            slot_id
        );

        return false;
    }

    if (device->descriptor_buffer.size < 8u)
    {
        kprintf(
            "[DESC%u BUFSIZE=%u!]",
            slot_id,
            device->descriptor_buffer.size
        );

        return false;
    }

    if (source[0] < 8u)
    {
        kprintf(
            "[DESC%u BAD8L=%u!]",
            slot_id,
            source[0]
        );

        return false;
    }

    if (source[1] != 1u)
    {
        kprintf(
            "[DESC%u BAD8T=%u!]",
            slot_id,
            source[1]
        );

        return false;
    }

    first_packet_size = source[7];

    actual_packet_size =
        xhci_decode_ep0_max_packet_size(
            device->speed,
            first_packet_size
        );

    if (actual_packet_size == 0)
    {
        kprintf("[DESC actual_packet_size == 0!]");
        return false;
    }

    if (actual_packet_size > 512u)
    {
        kprintf("[DESC actual_packet_size > 512u!]");
        return false;
    }

    if (!xhci_update_ep0_max_packet_size(
        device,
        actual_packet_size))
    {
        kprintf(
            "[DESC%u MPS!]",
            slot_id
        );

        return false;
    }

    if (!xhci_submit_evaluate_context(
        device,
        &command_trb_address))
    {
        kprintf(
            "[DESC%u EVSUB!]",
            slot_id
        );

        return false;
    }

    if (!xhci_wait_evaluate_context(
        device,
        command_trb_address))
    {
        kprintf(
            "[DESC%u EVWAIT!]",
            slot_id
        );

        return false;
    }

    if (!xhci_submit_get_device_descriptor_full(
        device,
        &status_trb_address))
    {
        kprintf(
            "[DESC%u SUB18!]",
            slot_id
        );

        return false;
    }

    if (!xhci_wait_device_descriptor(
        device,
        status_trb_address))
    {
        kprintf(
            "[DESC%u WAIT18!]",
            slot_id
        );

        return false;
    }

    source = (uint8_t *)device->descriptor_buffer.address;

    if (!xhci_parse_device_descriptor(
        source,
        18u,
        &parsed))
    {
        kprintf(
            "[DESC%u PARSE18!]",
            slot_id
        );

        return false;
    }

    if (!xhci_parse_device_identity(
        &parsed,
        &identity))
    {
        kprintf(
            "[DESC%u IDENTITY!]",
            slot_id
        );

        return false;
    }

    device->vendor_id = identity.vendor_id;
    device->product_id = identity.product_id;
    device->device_class = identity.device_class;
    device->device_subclass = identity.device_subclass;
    device->device_protocol = identity.device_protocol;
    device->usb_version = identity.usb_version;
    device->device_version = identity.device_version;
    device->configuration_count = identity.configuration_count;
    device->max_packet_size0 = actual_packet_size;
    device->manufacturer_string = identity.manufacturer_string;
    device->product_string = identity.product_string;
    device->serial_string = identity.serial_string;

    for (i = 0; i < 18u; ++i)
        descriptor[i] = source[i];

    return true;
}

uint16_t xhci_usb_le16(const uint8_t *data)
{
    return (uint16_t)data[0] | ((uint16_t)data[1] << 8);
}

static bool xhci_wait_transfer_event(uint8_t slot_id, uint8_t endpoint_id, uint64_t status_trb_address)
{
    XHCI_EVENT event;
    XHCI_EVENT_MATCH match;
    uint64_t setup_trb_address;
    uint64_t data_trb_address;
    uint64_t expected_trb_addresses[3];
    uint32_t i;
    uint32_t j;

    // Reset timeout state for this wait operation. A failed validation or failed transfer is not automatically a timeout.
    xhci_controller.transfer_timeout = false;

    if (slot_id == 0)                               return false;
    if (status_trb_address == 0)                    return false;
    if (status_trb_address < (2u * XHCI_TRB_SIZE))  return false;

    setup_trb_address = status_trb_address - (2u * XHCI_TRB_SIZE);
    data_trb_address = status_trb_address - XHCI_TRB_SIZE;

    /*
     * A Transfer Event may reference the Setup, Data, or Status TRB. Search for each exact TRB address directly in the queue.
     * xhci_event_queue_take_matching() removes only the matching event, leaving unrelated events in place.
     * This avoids removing and re-adding an unrelated event, which could otherwise starve the expected completion.
     */
    expected_trb_addresses[0] = setup_trb_address;
    expected_trb_addresses[1] = data_trb_address;
    expected_trb_addresses[2] = status_trb_address;

    match.type = XHCI_TRB_TYPE_TRANSFER_EVENT;
    match.slot_id = slot_id;
    match.endpoint_id = endpoint_id;

    match.match_type = true;
    match.match_slot_id = true;
    match.match_endpoint_id = true;
    match.match_parameter = true;

    for (i = 0; i < XHCI_TIMEOUT; ++i)
    {
        xhci_drain_events();

        // Try all three TRB pointers. The event queue compares Transfer Event pointers with the low four alignment bits masked off.
        for (j = 0; j < 3u; ++j)
        {
            match.parameter = expected_trb_addresses[j];

            if (!xhci_event_queue_take_matching(&match, &event))
            {
                continue;
            }

            // A completion error is a transfer failure, not a timeout. Keep timeout state false.
            if (event.completion_code != XHCI_COMPLETION_SUCCESS && event.completion_code != XHCI_COMPLETION_SHORT_PACKET)
            {
                kprintf("[XFER ERROR sid=%u ep=%u cc=%u trb=%08x:%08x]", slot_id, endpoint_id, event.completion_code, (uint32_t)(event.parameter >> 32), (uint32_t)event.parameter);
                return false;
            }

            return true;
        }

        xhci_delay_1ms();
    }

    // No completion referencing this transfer's Setup, Data, or Status TRB arrived within the timeout.
    xhci_controller.transfer_timeout = true;
    kprintf("[XFER TIMEOUT sid=%u ep=%u want=%08x:%08x]", slot_id, endpoint_id, (uint32_t)(status_trb_address >> 32), (uint32_t)status_trb_address);
    return false;
}

bool xhci_get_configuration_descriptor( // NOTE: used in xhci_prepare_hid_device()
    uint8_t slot_id,
    uint8_t configuration_index,
    uint8_t *configuration,
    uint16_t length
)
{
    XHCI_DEVICE *device;

    uint64_t status_trb_address;

    uint8_t *source;

    uint16_t total_length;

    uint32_t i;

    if (slot_id == 0)
    {
        kprintf("[CFG_DESC slot_id == 0!]");
        return false;
    }

    if (slot_id > xhci_controller.max_slots)
    {
        kprintf("[CFG_DESC > xhci_controller.max_slots!]");
        return false;
    }

    if (configuration == 0)
    {
        kprintf("[CFG_DESC configuration == 0!]");
        return false;
    }

    if (length < 9u)
    {
        kprintf("[CFG_DESC length < 9u!]");
        return false;
    }

    if (xhci_controller.mmio == 0)
    {
        kprintf("[CFG_DESC .mmio == 0!]");
        return false;
    }

    if (!xhci_controller.running)
    {
        kprintf("[CFG_DESC !xhci_controller.running!]");
        return false;
    }

    device = &xhci_controller.devices[slot_id - 1u];

    if (!device->allocated)
    {
        kprintf("[CFG_DESC !device->allocated!]");
        return false;
    }

    if (!device->addressed)
    {
        kprintf("[CFG_DESC !device->addressed!]");
        return false;
    }

    if (configuration_index >= device->configuration_count)
    {
        kprintf("[CFG_DESC >= device->configuration_count!]");
        return false;
    }

    if (!xhci_submit_get_descriptor(
        device,
        0x02u,
        configuration_index,
        9u,
        &status_trb_address))
    {
        kprintf("[CFG_DESC !xhci_submit_get_descriptor() Case1!]");
        return false;
    }

    if (!xhci_wait_transfer_event(
        slot_id,
        1u,
        status_trb_address))
    {
        kprintf("[CFG_DESC !xhci_wait_transfer_event() Case1!]");
        return false;
    }

    source = (uint8_t *)device->descriptor_buffer.address;

    if (source == 0)
    {
        kprintf("[CFG_DESC source == 0! Case1]");
        return false;
    }

    if (source[0] < 9u)
    {
        kprintf("[CFG_DESC source[0] < 9u!]");
        return false;
    }

    if (source[1] != 0x02u)
    {
        kprintf("[CFG_DESC source[1] != 0x02u!]");
        return false;
    }

    total_length = xhci_usb_le16(source + 2u);

    if (total_length < 9u)
    {
        kprintf("[CFG_DESC total_length < 9u!]");
        return false;
    }

    if (total_length > length)
    {
        kprintf("[CFG_DESC > length!]");
        return false;
    }

    if (total_length == 9u)
    {
        for (i = 0; i < 9u; ++i)
            configuration[i] = source[i];

        return true;
    }

    if (!xhci_submit_get_descriptor(
        device,
        0x02u,
        configuration_index,
        total_length,
        &status_trb_address))
    {
        kprintf("[CFG_DESC xhci_submit_get_descriptor() Case2!]");
        return false;
    }

    if (!xhci_wait_transfer_event(
        slot_id,
        1u,
        status_trb_address))
    {
        kprintf("[CFG_DESC xhci_wait_transfer_event() Case2!]");
        return false;
    }

    source = (uint8_t *)device->descriptor_buffer.address;

    if (source == 0)
    {
        kprintf("[CFG_DESC source == 0! Case2]");
        return false;
    }

    for (i = 0; i < total_length; ++i)
        configuration[i] = source[i];

    return true;
}

static bool xhci_parse_configuration_descriptor(
    const uint8_t *buffer,
    uint32_t length,
    XHCI_USB_CONFIGURATION_DESCRIPTOR *descriptor
)
{
    if (buffer == 0)
        return false;

    if (descriptor == 0)
        return false;

    if (length < 9u)
        return false;

    if (buffer[0] < 9u)
        return false;

    if (buffer[1] != 0x02u)
        return false;

    descriptor->bLength =
        buffer[0];

    descriptor->bDescriptorType =
        buffer[1];

    descriptor->wTotalLength =
        xhci_usb_le16(
            buffer + 2u
        );

    descriptor->bNumInterfaces =
        buffer[4];

    descriptor->bConfigurationValue =
        buffer[5];

    descriptor->iConfiguration =
        buffer[6];

    descriptor->bmAttributes =
        buffer[7];

    descriptor->bMaxPower =
        buffer[8];

    if (descriptor->wTotalLength < 9u)
        return false;

    if (descriptor->wTotalLength > length)
        return false;

    if (descriptor->bNumInterfaces == 0)
        return false;

    return true;
}

static bool xhci_parse_configuration(
    const uint8_t *configuration,
    uint16_t length,
    XHCI_CONFIGURATION_INFO *info
)
{
    uint32_t offset;
    uint8_t descriptor_length;
    uint8_t descriptor_type;
    uint8_t current_interface;
    uint8_t current_alternate;
    bool current_hid;
    XHCI_HID_INTERFACE_INFO *hid;

    if (configuration == 0)
    {
        kprintf("[PARSE Error 00 !]");
        return false;
    }

    if (info == 0)
    {
        kprintf("[PARSE Error 01 !]");
        return false;
    }

    if (length < 9u)
    {
        kprintf("[PARSE Error 02 !]");
        return false;
    }

    xhci_zero(
        info,
        sizeof(*info)
    );

    if (!xhci_parse_configuration_descriptor(
        configuration,
        length,
        &info->descriptor))
    {
        kprintf("[PARSE Error 03 !]");
        return false;
    }

    if (info->descriptor.wTotalLength < 9u)
    {
        kprintf("[PARSE Error 04 !]");
        return false;
    }

    if (info->descriptor.wTotalLength > length)
    {
        kprintf("[PARSE Error 05 !]");
        return false;
    }

    xhci_zero(
        info->hid_interfaces,
        sizeof(info->hid_interfaces)
    );

    info->total_length =
        info->descriptor.wTotalLength;

    info->interface_count =
        info->descriptor.bNumInterfaces;

    info->hid_interface_count = 0;

    current_interface = 0xFFu;
    current_alternate = 0;
    current_hid = false;

    offset = 0;

    while (offset < info->total_length)
    {
        if ((info->total_length - offset) < 2u)
        {
            kprintf("[PARSE Error 06 !]");
            return false;
        }

        descriptor_length =
            configuration[offset];

        descriptor_type =
            configuration[offset + 1u];

        if (descriptor_length < 2u)
        {
            kprintf("[PARSE Error 07 !]");
            return false;
        }

        if (descriptor_length >
            (info->total_length - offset))
        {
            kprintf("[PARSE Error 08 !]");
            return false;
        }

        if (descriptor_type == 0x04u)
        {
            uint8_t interface_class;
            uint8_t interface_subclass;
            uint8_t interface_protocol;
            uint8_t endpoint_count;

            if (descriptor_length < 9u)
            {
                kprintf("[PARSE Error 09 !]");
                return false;
            }

            current_interface =
                configuration[offset + 2u];

            current_alternate =
                configuration[offset + 3u];

            endpoint_count =
                configuration[offset + 4u];

            interface_class =
                configuration[offset + 5u];

            interface_subclass =
                configuration[offset + 6u];

            interface_protocol =
                configuration[offset + 7u];

            current_hid = false;

            if (interface_class == XHCI_USB_CLASS_HID &&
                (interface_subclass == XHCI_USB_HID_SUBCLASS_NONE ||
                 interface_subclass == XHCI_USB_HID_SUBCLASS_BOOT))
            {
                if (info->hid_interface_count >=
                    XHCI_MAX_HID_INTERFACES)
                {
                    kprintf("[PARSE Error 0A !]");
                    return false;
                }

                hid =
                    &info->hid_interfaces[
                        info->hid_interface_count
                    ];

                xhci_zero(
                    hid,
                    sizeof(*hid)
                );

                hid->interface_number =
                    current_interface;

                hid->alternate_setting =
                    current_alternate;

                hid->interface_class =
                    interface_class;

                hid->interface_subclass =
                    interface_subclass;

                hid->interface_protocol =
                    interface_protocol;

                hid->endpoint_count =
                    endpoint_count;

                if (interface_protocol == XHCI_USB_HID_PROTOCOL_KEYBOARD)
                {
                    hid->type = XHCI_HID_DEVICE_KEYBOARD;
                }
                else if (interface_protocol == XHCI_USB_HID_PROTOCOL_MOUSE)
                {
                    hid->type = XHCI_HID_DEVICE_MOUSE;
                }
                else
                {
                    hid->type = XHCI_HID_DEVICE_NONE;
                }

                current_hid = true;

                ++info->hid_interface_count;
            }

            offset += descriptor_length;
            continue;
        }

        if (descriptor_type == 0x21u &&
            current_hid)
        {
            uint8_t num_descriptors;
            uint8_t report_type;

            if (descriptor_length < 9u)
            {
                kprintf("[PARSE Error HID_DESC!]");
                return false;
            }

            if (info->hid_interface_count == 0)
            {
                kprintf("[PARSE Error HID_COUNT!]");
                return false;
            }

            hid =
            &info->hid_interfaces[
                info->hid_interface_count - 1u
            ];

            num_descriptors =
            configuration[offset + 5u];

            report_type =
            configuration[offset + 6u];

            if (num_descriptors == 0)
            {
                kprintf("[PARSE Error HID_NO_REPORT!]");
                return false;
            }

            if (report_type != 0x22u)
            {
                kprintf("[PARSE Error HID_REPORT_TYPE!]");
                return false;
            }

            hid->report_descriptor_length =
            xhci_usb_le16(
                configuration +
                offset +
                7u
            );

            if (hid->report_descriptor_length == 0)
            {
                kprintf("[PARSE Error HID_REPORT_LEN!]");
                return false;
            }
        }

        if (descriptor_type == 0x05u &&
            current_hid)
        {
            if (descriptor_length < 7u)
            {
                kprintf("[PARSE Error 0B !]");
                return false;
            }

            if (info->hid_interface_count == 0)
            {
                kprintf("[PARSE Error 0C !]");
                return false;
            }

            hid =
                &info->hid_interfaces[
                    info->hid_interface_count - 1u
                ];

            if ((configuration[offset + 3u] & 0x03u) == 0x03u)
            {
                uint8_t endpoint_address;
                uint16_t max_packet;
                uint8_t interval;

                endpoint_address =
                    configuration[offset + 2u];

                max_packet =
                    xhci_usb_le16(
                        configuration +
                        offset +
                        4u
                    );

                max_packet &= 0x07FFu;

                interval =
                    configuration[offset + 6u];

                if ((endpoint_address & 0x80u) != 0)
                {
                    if (hid->interrupt_in_endpoint == 0)
                    {
                        hid->interrupt_in_endpoint =
                            endpoint_address;

                        hid->interrupt_in_max_packet =
                            max_packet;

                        hid->interrupt_in_interval =
                            interval;
                    }
                }
                else
                {
                    if (hid->interrupt_out_endpoint == 0)
                    {
                        hid->interrupt_out_endpoint =
                            endpoint_address;

                        hid->interrupt_out_max_packet =
                            max_packet;

                        hid->interrupt_out_interval =
                            interval;
                    }
                }
            }
        }

        offset += descriptor_length;
    }

    if (info->hid_interface_count == 0)
        return false;

    for (offset = 0;
         offset < info->hid_interface_count;
         ++offset)
    {
        hid =
            &info->hid_interfaces[offset];

        if (hid->interface_class !=
            XHCI_USB_CLASS_HID)
        {
            kprintf("[PARSE Error 0F !]");
            return false;
        }

        if (hid->interface_subclass !=
            XHCI_USB_HID_SUBCLASS_NONE &&
            hid->interface_subclass !=
            XHCI_USB_HID_SUBCLASS_BOOT)
        {
            kprintf("[PARSE Error 10 !]");
            return false;
        }

        if (hid->interface_protocol != 0u &&
            hid->interface_protocol !=
            XHCI_USB_HID_PROTOCOL_KEYBOARD &&
            hid->interface_protocol !=
            XHCI_USB_HID_PROTOCOL_MOUSE)
        {
            kprintf("[PARSE Error 11 !]");
            return false;
        }

        if (hid->interrupt_in_endpoint == 0)
        {
            kprintf("[PARSE Error 12 !]");
            return false;
        }

        if (hid->interrupt_in_max_packet == 0)
        {
            kprintf("[PARSE Error 13 !]");
            return false;
        }

        if (hid->interrupt_in_interval == 0)
        {
            kprintf("[PARSE Error 14 !]");
            return false;
        }

        if (hid->report_descriptor_length == 0)
        {
            kprintf("[PARSE Error HID_REPORT_LEN!]");
            return false;
        }
    }

    return true;
}

static bool xhci_store_hid_interface(
    XHCI_DEVICE *device,
    const XHCI_HID_INTERFACE *hid
)
{
    uint8_t index;

    if (device == 0)
    {
        kprintf("[HID_interface Error 0 !]");
        return false;
    }

    if (hid == 0)
    {
        kprintf("[HID_interface Error 1 !]");
        return false;
    }

    if (hid->type == XHCI_HID_DEVICE_NONE &&
        hid->interface_protocol !=
        XHCI_USB_HID_PROTOCOL_NONE)
    {
        kprintf("[HID_interface Error 2 !]");
        return false;
    }

    if (hid->interrupt_in_endpoint == 0)
    {
        kprintf("[HID_interface Error 3 !]");
        return false;
    }

    if (hid->interrupt_in_max_packet == 0)
    {
        kprintf("[HID_interface Error 4 !]");
        return false;
    }

    if (device->hid_interface_count >= XHCI_MAX_HID_INTERFACES)
    {
        kprintf("[HID_interface Error 5 !]");
        return false;
    }

    index = device->hid_interface_count;

    device->hid_interfaces[index] = *hid;

    device->hid_interface_count = (uint8_t)(index + 1u);

    return true;
}

static uint8_t xhci_hid_interval(
    XHCI_DEVICE *device,
    uint8_t interval
)
{
    uint32_t microframes;
    uint8_t exponent;

    if (device == 0)
        return 0;

    if (interval == 0)
        return 0;

    if (device->speed ==
        XHCI_PORT_SPEED_LOW ||
        device->speed ==
        XHCI_PORT_SPEED_FULL)
    {
        microframes =
            (uint32_t)interval * 8u;

        exponent = 3u;

        while (exponent < 10u &&
            (1u << (exponent + 1u)) <=
            microframes)
        {
            ++exponent;
        }

        return exponent;
    }

    if (device->speed ==
        XHCI_PORT_SPEED_HIGH ||
        device->speed ==
        XHCI_PORT_SPEED_SUPER ||
        device->speed ==
        XHCI_PORT_SPEED_SUPER_PLUS)
    {
        if (interval > 16u)
            interval = 16u;

        return (uint8_t)(interval - 1u);
    }

    return 0;
}


static bool xhci_initialize_hid_endpoint_contexts(
    XHCI_DEVICE *device,
    uint8_t hid_count
)
{
    uint8_t *input;
    uint32_t *control;
    uint32_t *slot;
    uint32_t *endpoint;

    uint8_t i;
    uint8_t endpoint_id;
    uint8_t interval;

    uint32_t context_entries;
    uint32_t max_packet_size;

    uint64_t dequeue;

    if (device == 0)
        return false;

    if (!device->allocated || !device->addressed)
        return false;

    if (hid_count == 0 ||
        hid_count > XHCI_MAX_HID_INTERFACES ||
        hid_count > device->hid_interface_count)
    {
        return false;
    }

    input = (uint8_t *)device->input_context.address;

    if (input == 0 ||
        device->input_context.physical == 0)
    {
        return false;
    }

    xhci_zero_context_array(
        input,
        XHCI_INPUT_CONTEXT_CONTEXTS
    );

    control = (uint32_t *)input;

    control[0] = 0;
    control[1] = XHCI_INPUT_CONTROL_ADD_SLOT;

    slot =
    (uint32_t *)(
        input + xhci_controller.context_size
    );

    slot[0] =
    device->route_string &
    XHCI_SLOT_CONTEXT_ROUTE_STRING_MASK;

    slot[0] |=
    ((uint32_t)device->speed <<
    XHCI_SLOT_CONTEXT_SPEED_SHIFT) &
    XHCI_SLOT_CONTEXT_SPEED_MASK;

    if (device->is_hub)
    {
        slot[0] |= XHCI_SLOT_CONTEXT_HUB;

        if (device->hub_multi_tt)
            slot[0] |= XHCI_SLOT_CONTEXT_MTT;
    }

    context_entries = 1u;

    for (i = 0; i < hid_count; ++i)
    {
        if (!device->hid_endpoints[i].present)
            return false;

        endpoint_id =
        device->hid_endpoints[i].endpoint_id;

        if (endpoint_id == 0 ||
            endpoint_id > XHCI_MAX_ENDPOINT_ID)
        {
            return false;
        }

        if (endpoint_id > context_entries)
            context_entries = endpoint_id;
    }

    slot[0] |=
    (context_entries <<
    XHCI_SLOT_CONTEXT_CONTEXT_ENTRIES_SHIFT) &
    XHCI_SLOT_CONTEXT_CONTEXT_ENTRIES_MASK;

    slot[1] =
    ((uint32_t)device->root_port_id <<
    XHCI_SLOT_CONTEXT_ROOT_HUB_PORT_SHIFT) &
    XHCI_SLOT_CONTEXT_ROOT_HUB_PORT_MASK;

    xhci_fill_slot_topology_context(device, slot);

    for (i = 0; i < hid_count; ++i)
    {
        endpoint_id =
        device->hid_endpoints[i].endpoint_id;

        control[1] |= 1u << endpoint_id;

        endpoint =
        (uint32_t *)(
            input +
            ((uint32_t)(endpoint_id + 1u) *
            xhci_controller.context_size)
        );

        interval =
        xhci_hid_interval(
            device,
            device->hid_endpoints[i].interval
        );

        if (interval == 0)
            return false;

        max_packet_size =
        device->hid_endpoints[i].max_packet_size;

        if (max_packet_size == 0)
            return false;

        endpoint[0] =
        ((uint32_t)interval <<
        XHCI_EP_CONTEXT_INTERVAL_SHIFT) &
        XHCI_EP_CONTEXT_INTERVAL_MASK;

        endpoint[1] =
        3u << XHCI_EP_CONTEXT_ERROR_COUNT_SHIFT;

        endpoint[1] |=
        XHCI_EP_CONTEXT_TYPE_INTERRUPT_IN <<
        XHCI_EP_CONTEXT_TYPE_SHIFT;

        endpoint[1] |=
        (max_packet_size <<
        XHCI_EP_CONTEXT_MAX_PACKET_SHIFT) &
        XHCI_EP_CONTEXT_MAX_PACKET_MASK;

        dequeue =
        (uint64_t)device->hid_endpoints[i]
        .transfer_ring.physical;

        if (dequeue == 0)
            return false;

        dequeue &= ~0x0Full;
        dequeue |= XHCI_EP_CONTEXT_DEQUEUE_DCS;

        endpoint[2] = (uint32_t)dequeue;
        endpoint[3] = (uint32_t)(dequeue >> 32);
        endpoint[4] = 8u;
    }

    return true;
}

bool xhci_submit_hid_control_request(
    XHCI_DEVICE *device,
    uint8_t request_type,
    uint8_t request,
    uint16_t value,
    uint16_t index,
    uint64_t *status_trb_address
)
{
    uint8_t *setup;
    uint8_t *status;

    uint32_t setup_index;
    uint32_t status_index;

    uint32_t setup_control;
    uint32_t status_control;

    if (device == 0)
        return false;

    if (status_trb_address == 0)
        return false;

    if (!device->allocated)
        return false;

    if (!device->addressed)
        return false;

    setup_index =
        device->ep0_ring_enqueue;

    if (setup_index >=
        XHCI_EP0_RING_TRBS - 1u)
    {
        return false;
    }

    if (!xhci_ep0_get_trb(
        device,
        setup_index,
        &setup))
    {
        return false;
    }

    *(uint32_t *)(setup + 0u) =
        ((uint32_t)request_type) |
        ((uint32_t)request << 8) |
        ((uint32_t)value << 16);

    *(uint32_t *)(setup + 4u) =
        (uint32_t)index;

    *(uint32_t *)(setup + 8u) =
        8u;

    setup_control =
        (XHCI_TRB_TYPE_SETUP_STAGE <<
        XHCI_TRB_TYPE_SHIFT) |
        (1u << 6) |
        device->ep0_ring_cycle;

    *(volatile uint32_t *)(setup + 12u) =
        setup_control;

    __asm__ volatile("" ::: "memory");

    xhci_ep0_ring_advance(device);

    status_index =
        device->ep0_ring_enqueue;

    if (!xhci_ep0_get_trb(
        device,
        status_index,
        &status))
    {
        return false;
    }

    *(uint32_t *)(status + 0u) =
        0;

    *(uint32_t *)(status + 4u) =
        0;

    *(uint32_t *)(status + 8u) =
        0;

    status_control =
        (XHCI_TRB_TYPE_STATUS_STAGE <<
        XHCI_TRB_TYPE_SHIFT) |
        (1u << 5) |
        device->ep0_ring_cycle;

    if ((request_type & 0x80u) == 0)
        status_control |= (1u << 16);

    *(volatile uint32_t *)(status + 12u) =
        status_control;

    __asm__ volatile("" ::: "memory");

    *status_trb_address =
        (uint64_t)
        device->ep0_ring.physical +
        ((uint64_t)status_index *
        XHCI_TRB_SIZE);

    xhci_ep0_ring_advance(device);

    __asm__ volatile("" ::: "memory");

    return xhci_ring_ep0_doorbell(
        device->slot_id
    );
}

bool xhci_wait_hid_control_request(
    XHCI_DEVICE *device,
    uint64_t status_trb_address
)
{
    /*
     * Clear stale timeout state even if validation fails
     * before the shared transfer wait can be called.
     */
    //xhci_transfer_timeout = false;
    xhci_controller.transfer_timeout = false;

    if (device == 0)
    {
        kprintf("[xhci_wait_hid_ctrl device == 0!]");
        return false;
    }

    if (!device->allocated)
    {
        kprintf("[xhci_wait_hid_ctrl !device->allocated!]");
        return false;
    }

    if (!device->addressed)
    {
        kprintf("[xhci_wait_hid_ctrl !device->addressed!]");
        return false;
    }

    if (device->slot_id == 0)
    {
        kprintf("[xhci_wait_hid_ctrl slot_id == 0!]");
        return false;
    }

    if (status_trb_address == 0)
    {
        kprintf("[xhci_wait_hid_ctrl status_trb_address == 0!]");
        return false;
    }

    return xhci_wait_transfer_event(
        device->slot_id,
        1u,
        status_trb_address
    );
}

bool xhci_submit_set_interface(
    XHCI_DEVICE *device,
    uint8_t interface_number,
    uint8_t alternate_setting
)
{
    uint64_t status_trb_address;

    if (device == 0)
        return false;

    if (!device->allocated)
        return false;

    if (!device->addressed)
        return false;

    if (!xhci_submit_hid_control_request(
        device,
        USB_REQUEST_TYPE_STANDARD_INTERFACE,
        USB_REQUEST_SET_INTERFACE,
        alternate_setting,
        interface_number,
        &status_trb_address))
    {
        return false;
    }

    return xhci_wait_hid_control_request(
        device,
        status_trb_address
    );
}

static bool xhci_parse_hub_configuration(
    const uint8_t *configuration,
    uint16_t length,
    XHCI_HUB_CONFIGURATION *info
)
{
    uint32_t offset;
    uint16_t total_length;

    bool have_alt0;
    bool have_alt1;
    bool endpoint_found;

    bool current_hub;
    uint8_t current_interface;
    uint8_t current_alternate;
    uint8_t current_protocol;

    uint8_t alt0_interface;
    uint8_t alt1_interface;
    uint8_t alt0_protocol;
    uint8_t alt1_protocol;

    uint8_t alt0_endpoint;
    uint8_t alt1_endpoint;

    uint16_t alt0_max_packet;
    uint16_t alt1_max_packet;

    uint8_t alt0_interval;
    uint8_t alt1_interval;

    if (configuration == 0 || info == 0)
        return false;

    if (length < 9u)
        return false;

    if (configuration[0] < 9u ||
        configuration[1] != USB_DESCRIPTOR_TYPE_CONFIGURATION)
    {
        return false;
    }

    total_length =
        xhci_usb_le16(configuration + 2u);

    if (total_length < 9u ||
        total_length > length)
    {
        return false;
    }

    if (configuration[4] == 0)
        return false;

    xhci_zero(info, sizeof(*info));

    info->descriptor.bLength =
        configuration[0];

    info->descriptor.bDescriptorType =
        configuration[1];

    info->descriptor.wTotalLength =
        total_length;

    info->descriptor.bNumInterfaces =
        configuration[4];

    info->descriptor.bConfigurationValue =
        configuration[5];

    info->descriptor.iConfiguration =
        configuration[6];

    info->descriptor.bmAttributes =
        configuration[7];

    info->descriptor.bMaxPower =
        configuration[8];

    have_alt0 = false;
    have_alt1 = false;
    endpoint_found = false;

    current_hub = false;
    current_interface = 0;
    current_alternate = 0;
    current_protocol = 0;

    alt0_interface = 0;
    alt1_interface = 0;
    alt0_protocol = 0;
    alt1_protocol = 0;

    alt0_endpoint = 0;
    alt1_endpoint = 0;

    alt0_max_packet = 0;
    alt1_max_packet = 0;

    alt0_interval = 0;
    alt1_interval = 0;

    offset = 9u;

    while (offset < total_length)
    {
        uint8_t descriptor_length;
        uint8_t descriptor_type;

        if ((total_length - offset) < 2u)
            return false;

        descriptor_length =
            configuration[offset];

        descriptor_type =
            configuration[offset + 1u];

        if (descriptor_length < 2u)
            return false;

        if (descriptor_length > (total_length - offset))
            return false;

        if (descriptor_type == USB_DESCRIPTOR_TYPE_INTERFACE)
        {
            if (descriptor_length < 9u)
                return false;

            current_interface =
                configuration[offset + 2u];

            current_alternate =
                configuration[offset + 3u];

            current_hub =
                configuration[offset + 5u] == 0x09u;

            current_protocol =
                configuration[offset + 7u];

            if (current_hub)
            {
                if (current_alternate == 0u)
                {
                    have_alt0 = true;

                    alt0_interface =
                        current_interface;

                    alt0_protocol =
                        current_protocol;
                }
                else if (current_alternate == 1u)
                {
                    have_alt1 = true;

                    alt1_interface =
                        current_interface;

                    alt1_protocol =
                        current_protocol;
                }
            }
        }
        else if (descriptor_type == USB_DESCRIPTOR_TYPE_ENDPOINT)
        {
            uint8_t endpoint_address;
            uint8_t attributes;
            uint16_t max_packet;
            uint8_t interval;

            if (descriptor_length < 7u)
                return false;

            if (!current_hub)
            {
                offset += descriptor_length;
                continue;
            }

            endpoint_address =
                configuration[offset + 2u];

            attributes =
                configuration[offset + 3u];

            max_packet =
                xhci_usb_le16(configuration + offset + 4u);

            interval =
                configuration[offset + 6u];

            max_packet &= 0x07FFu;

            if ((endpoint_address & 0x80u) != 0 &&
                (attributes & 0x03u) == 0x03u &&
                max_packet != 0 &&
                interval != 0)
            {
                if (current_alternate == 0u)
                {
                    alt0_endpoint =
                        endpoint_address;

                    alt0_max_packet =
                        max_packet;

                    alt0_interval =
                        interval;
                }
                else if (current_alternate == 1u)
                {
                    alt1_endpoint =
                        endpoint_address;

                    alt1_max_packet =
                        max_packet;

                    alt1_interval =
                        interval;
                }
            }
        }

        offset += descriptor_length;
    }

    /*
     * Prefer alternate setting 1 when it provides a valid
     * interrupt-IN endpoint, preserving the existing behavior.
     */
    if (have_alt1 &&
        alt1_endpoint != 0 &&
        alt1_max_packet != 0 &&
        alt1_interval != 0)
    {
        info->interface_number =
            alt1_interface;

        info->alternate_setting = 1u;

        info->interface_protocol =
            alt1_protocol;

        info->endpoint_address =
            alt1_endpoint;

        info->endpoint_max_packet =
            alt1_max_packet;

        info->endpoint_interval =
            alt1_interval;

        endpoint_found = true;
    }
    else if (have_alt0 &&
             alt0_endpoint != 0 &&
             alt0_max_packet != 0 &&
             alt0_interval != 0)
    {
        info->interface_number =
            alt0_interface;

        info->alternate_setting = 0u;

        info->interface_protocol =
            alt0_protocol;

        info->endpoint_address =
            alt0_endpoint;

        info->endpoint_max_packet =
            alt0_max_packet;

        info->endpoint_interval =
            alt0_interval;

        endpoint_found = true;
    }

    return endpoint_found;
}

static bool xhci_initialize_hub_transfer_ring(
    XHCI_HUB_ENDPOINT *endpoint
)
{
    uint8_t *ring;
    uint32_t link_offset;
    uint32_t *control;

    if (endpoint == 0)
        return false;

    if (endpoint->transfer_ring.address == 0)
        return false;

    ring =
        (uint8_t *)
        endpoint->transfer_ring.address;

    xhci_zero(
        ring,
        endpoint->transfer_ring.size
    );

    link_offset =
        (XHCI_HID_TRANSFER_RING_TRBS - 1u) *
        XHCI_TRB_SIZE;

    *(uint32_t *)(ring + link_offset + 0u) =
        (uint32_t)endpoint->transfer_ring.physical;

    *(uint32_t *)(ring + link_offset + 4u) =
        (uint32_t)(
            (uint64_t)
            endpoint->transfer_ring.physical >> 32
        );

    *(uint32_t *)(ring + link_offset + 8u) =
        0;

    control =
        (uint32_t *)(ring + link_offset + 12u);

    *control =
        (XHCI_TRB_TYPE_LINK <<
        XHCI_TRB_TYPE_SHIFT) |
        XHCI_TRB_LINK_TC |
        XHCI_TRB_CYCLE;

    endpoint->transfer_ring_enqueue =
        0;

    endpoint->transfer_ring_cycle =
        1u;

    endpoint->transfer_pending =
        false;

    endpoint->status_length =
        0;

    return true;
}

static bool xhci_allocate_hub_endpoint(
    XHCI_DEVICE *device
)
{
    uint32_t ring_size;
    uint32_t status_size;
    uint8_t endpoint_id;

    if (device == 0)
        return false;

    if (!device->allocated)
        return false;

    if (!device->addressed)
        return false;

    if (!device->is_hub)
        return false;

    if (device->hub_configuration_info.endpoint_address == 0)
        return false;

    if (device->hub_configuration_info.endpoint_max_packet == 0)
        return false;

    if (device->hub_configuration_info.endpoint_interval == 0)
        return false;

    endpoint_id =
        XHCI_EP_ID_FROM_ADDRESS(
            device->hub_configuration_info.endpoint_address
        );

    if (endpoint_id == 0 ||
        endpoint_id > XHCI_MAX_ENDPOINT_ID)
    {
        return false;
    }

    xhci_zero(
        &device->hub_endpoint,
        sizeof(device->hub_endpoint)
    );

    device->hub_endpoint.present = true;

    device->hub_endpoint.interface_number =
        device->hub_configuration_info.interface_number;

    device->hub_endpoint.alternate_setting =
        device->hub_configuration_info.alternate_setting;

    device->hub_endpoint.endpoint_address =
        device->hub_configuration_info.endpoint_address;

    device->hub_endpoint.endpoint_id =
        endpoint_id;

    device->hub_endpoint.max_packet_size =
        device->hub_configuration_info.endpoint_max_packet;

    device->hub_endpoint.interval =
        device->hub_configuration_info.endpoint_interval;

    device->hub_endpoint.change_bitmap_length = 0;

    ring_size =
        XHCI_HID_TRANSFER_RING_TRBS *
        XHCI_TRB_SIZE;

    if (!dma_alloc(
        ring_size,
        64u,
        &device->hub_endpoint.transfer_ring))
    {
        return false;
    }

    status_size = 32u;

    if (!dma_alloc(
        status_size,
        64u,
        &device->hub_endpoint.status_buffer))
    {
        return false;
    }

    if (device->hub_endpoint.status_buffer.address == 0)
        return false;

    if (device->hub_endpoint.status_buffer.physical == 0)
        return false;

    xhci_zero(
        device->hub_endpoint.status_buffer.address,
        device->hub_endpoint.status_buffer.size
    );

    if (!xhci_initialize_hub_transfer_ring(
        &device->hub_endpoint))
    {
        return false;
    }

    return true;
}

static void xhci_hub_transfer_ring_advance(
    XHCI_HUB_ENDPOINT *endpoint
)
{
    uint8_t *ring;
    uint32_t link_offset;
    uint32_t *control;

    if (endpoint == 0)
        return;

    if (endpoint->transfer_ring.address == 0)
        return;

    if (endpoint->transfer_ring_enqueue >=
        XHCI_HID_TRANSFER_RING_TRBS - 2u)
    {
        ring =
            (uint8_t *)
            endpoint->transfer_ring.address;

        link_offset =
            (XHCI_HID_TRANSFER_RING_TRBS - 1u) *
            XHCI_TRB_SIZE;

        control =
            (uint32_t *)(
                ring +
                link_offset +
                12u
            );

        *control =
            (*control &
            ~XHCI_TRB_CYCLE) |
            (endpoint->transfer_ring_cycle &
            XHCI_TRB_CYCLE);

        endpoint->transfer_ring_cycle ^=
            1u;

        endpoint->transfer_ring_enqueue =
            0;
    }
    else
    {
        ++endpoint->transfer_ring_enqueue;
    }
}

static bool xhci_submit_hub_interrupt_in(
    XHCI_DEVICE *device
)
{
    XHCI_HUB_ENDPOINT *endpoint;

    uint8_t *ring;
    uint32_t index;
    uint32_t offset;
    uint32_t control;
    uint32_t doorbell_offset;
    uint32_t length;

    uint64_t buffer;

    if (device == 0)
        return false;

    if (!device->is_hub)
        return false;

    if (!device->configured)
        return false;

    endpoint =
        &device->hub_endpoint;

    if (!endpoint->present)
        return false;

    if (!endpoint->configured)
        return false;

    if (endpoint->transfer_pending)
        return false;

    ring =
        (uint8_t *)
        endpoint->transfer_ring.address;

    if (ring == 0)
        return false;

    if (endpoint->status_buffer.address == 0)
        return false;

    length =
        endpoint->change_bitmap_length;

    if (length == 0)
        return false;

    index =
        endpoint->transfer_ring_enqueue;

    if (index >=
        XHCI_HID_TRANSFER_RING_TRBS - 1u)
    {
        return false;
    }

    offset =
        index *
        XHCI_TRB_SIZE;

    buffer =
        (uint64_t)
        endpoint->status_buffer.physical;

    xhci_zero(
        endpoint->status_buffer.address,
        endpoint->status_buffer.size
    );

    endpoint->status_length = 0;
    endpoint->change_pending = false;

    *(uint32_t *)(ring + offset + 0u) =
        (uint32_t)buffer;

    *(uint32_t *)(ring + offset + 4u) =
        (uint32_t)(buffer >> 32);

    *(uint32_t *)(ring + offset + 8u) =
        length;

    control =
        (XHCI_TRB_TYPE_NORMAL <<
        XHCI_TRB_TYPE_SHIFT) |
        XHCI_TRB_NORMAL_IOC |
        XHCI_TRB_NORMAL_ISP;

    *(uint32_t *)(ring + offset + 12u) =
        control;

    *(volatile uint32_t *)(ring + offset + 12u) =
        control |
        (endpoint->transfer_ring_cycle &
        XHCI_TRB_CYCLE);

    endpoint->transfer_pending = true;

    xhci_hub_transfer_ring_advance(
        endpoint
    );

    doorbell_offset =
        xhci_controller.dboff +
        ((uint32_t)device->slot_id * 4u);

    if (!xhci_range_valid(
        doorbell_offset,
        sizeof(uint32_t)))
    {
        endpoint->transfer_pending = false;
        return false;
    }

    *(volatile uint32_t *)(
        xhci_controller.mmio +
        doorbell_offset
    ) =
        endpoint->endpoint_id;

    return true;
}

static bool xhci_consume_hub_transfer_event(
    XHCI_DEVICE *device,
    const XHCI_EVENT *event
)
{
    XHCI_HUB_ENDPOINT *endpoint;
    uint32_t residual;
    uint32_t length;

    if (device == 0)
        return false;

    if (event == 0)
        return false;

    endpoint =
        &device->hub_endpoint;

    if (!endpoint->present)
        return false;

    if (event->type !=
        XHCI_TRB_TYPE_TRANSFER_EVENT)
    {
        return false;
    }

    if (event->slot_id !=
        device->slot_id)
    {
        return false;
    }

    if (event->endpoint_id !=
        endpoint->endpoint_id)
    {
        return false;
    }

    if (!endpoint->transfer_pending)
        return false;

    endpoint->transfer_pending = false;
    endpoint->status_length = 0;

    if (event->completion_code !=
        XHCI_COMPLETION_SUCCESS &&
        event->completion_code !=
        XHCI_COMPLETION_SHORT_PACKET)
    {
        kprintf(
            "[HUB XFER FAIL slot=%u ep=%u cc=%u len=%u]",
            event->slot_id,
            event->endpoint_id,
            event->completion_code,
            event->transfer_length
        );

        return false;
    }

    residual =
        event->transfer_length;

    if (residual >
        endpoint->change_bitmap_length)
    {
        kprintf(
            "[HUB XFER BAD RES slot=%u res=%u req=%u]",
            device->slot_id,
            residual,
            endpoint->change_bitmap_length
        );

        return false;
    }

    length =
        endpoint->change_bitmap_length -
        residual;

    if (length == 0)
        return false;

    endpoint->status_length =
        (uint16_t)length;

    endpoint->change_pending =
        true;

    return true;
}

static bool xhci_submit_configure_endpoint_command(
    XHCI_DEVICE *device,
    uint64_t *command_trb_address
)
{
    uint8_t *ring;
    uint32_t index;
    uint32_t offset;
    uint32_t control;
    uint64_t input_context;

    if (device == 0)
    {
        kprintf("[xhci_cfg_end Error 0 !]");
        return false;
    }

    if (command_trb_address == 0)
    {
        kprintf("[xhci_cfg_end Error 1 !]");
        return false;
    }

    if (!device->allocated)
    {
        kprintf("[xhci_cfg_end Error 2 !]");
        return false;
    }

    if (device->slot_id == 0)
    {
        kprintf("[xhci_cfg_end Error 3 !]");
        return false;
    }

    if (device->slot_id > xhci_controller.max_slots)
    {
        kprintf("[xhci_cfg_end Error 4 !]");
        return false;
    }

    if (device->input_context.physical == 0)
    {
        kprintf("[xhci_cfg_end Error 5 !]");
        return false;
    }

    if (xhci_controller.dma.command_ring.address == 0)
    {
        kprintf("[xhci_cfg_end Error 6 !]");
        return false;
    }

    if (!xhci_command_ring_prepare(&index))
    {
        kprintf("[xhci_cfg_end Error 7 !]");
        return false;
    }

    ring =
        (uint8_t *)
        xhci_controller.dma.command_ring.address;

    offset =
        index *
        XHCI_TRB_SIZE;

    input_context =
        (uint64_t)
        device->input_context.physical;

    *(uint32_t *)(ring + offset + 0u) =
        (uint32_t)input_context;

    *(uint32_t *)(ring + offset + 4u) =
        (uint32_t)(input_context >> 32);

    *(uint32_t *)(ring + offset + 8u) =
        0;

    control =
        (XHCI_TRB_TYPE_CONFIGURE_ENDPOINT <<
        XHCI_TRB_TYPE_SHIFT) |
        (((uint32_t)device->slot_id <<
        XHCI_ADDRESS_DEVICE_SLOT_SHIFT) &
        XHCI_ADDRESS_DEVICE_SLOT_MASK) |
        (xhci_controller.dma.command_cycle &
        XHCI_TRB_CYCLE);

    *(uint32_t *)(ring + offset + 12u) =
        control;

    *command_trb_address =
        (uint64_t)
        xhci_controller.dma.command_ring.physical +
        ((uint64_t)index *
        XHCI_TRB_SIZE);

    if (!xhci_command_ring_advance())
    {
        kprintf("[xhci_cfg_end Error 8 !]");
        return false;
    }

    if (!xhci_range_valid(
        xhci_controller.dboff,
        sizeof(uint32_t)))
    {
        kprintf("[xhci_cfg_end Error 9 !]");
        return false;
    }

    *(volatile uint32_t *)(
        xhci_controller.mmio +
        xhci_controller.dboff
    ) = 0;

    return true;
}

static bool xhci_wait_configure_endpoint(
    XHCI_DEVICE *device,
    uint64_t command_trb_address
)
{
    XHCI_EVENT event;
    XHCI_EVENT_MATCH match;
    uint32_t i;

    if (device == 0)
    {
        kprintf("[xhci_wait_cfg Error 0 !]");
        return false;
    }

    if (command_trb_address == 0)
    {
        kprintf("[xhci_wait_cfg Error 1 !]");
        return false;
    }

    match.type =
        XHCI_TRB_TYPE_COMMAND_COMPLETION;

    match.slot_id =
        device->slot_id;

    match.endpoint_id = 0;
    match.parameter =
        command_trb_address;

    match.match_type = true;
    match.match_slot_id = true;
    match.match_endpoint_id = false;
    match.match_parameter = true;

    for (i = 0;
         i < XHCI_TIMEOUT;
         ++i)
    {
        xhci_drain_events();

        if (!xhci_event_queue_take_matching(
            &match,
            &event))
        {
            xhci_delay_1ms();
            continue;
        }

        if (event.completion_code !=
            XHCI_COMPLETION_SUCCESS)
        {
            kprintf("[xhci_wait_cfg Error 2 !]");
            return false;
        }

        return true;
    }

    kprintf("[xhci_wait_cfg Error 3 !]");
    return false;
}

static bool xhci_set_configuration(
    XHCI_DEVICE *device,
    uint8_t configuration_value
)
{
    uint64_t status_trb_address;

    if (device == 0)
    {
        kprintf("[xhci_set_cfg Error 0 !]");
        return false;
    }

    if (!device->allocated)
    {
        kprintf("[xhci_set_cfg Error 1 !]");
        return false;
    }

    if (!device->addressed)
    {
        kprintf("[xhci_set_cfg Error 2 !]");
        return false;
    }

    if (configuration_value == 0)
    {
        kprintf("[xhci_set_cfg Error 3 !]");
        return false;
    }

    if (!xhci_submit_hid_control_request(
        device,
        0x00u,
        0x09u,
        configuration_value,
        0,
        &status_trb_address))
    {
        kprintf("[xhci_set_cfg Error 4 !]");
        return false;
    }

    if (!xhci_wait_hid_control_request(
        device,
        status_trb_address))
    {
        kprintf("[xhci_set_cfg !xhci_wait_hid_control_request()!]");
        return false;
    }

    device->configuration_value =
    configuration_value;

    device->configured =
    true;

    return true;
}

static bool xhci_set_hid_boot_protocol_interface(
    XHCI_DEVICE *device,
    uint8_t interface_number,
    XHCI_HID_DEVICE_TYPE hid_type
)
{
    uint64_t status_trb_address;

    if (device == 0)
        return false;

    if (hid_type != XHCI_HID_DEVICE_KEYBOARD &&
        hid_type != XHCI_HID_DEVICE_MOUSE)
    {
        return false;
    }

    if (!xhci_submit_hid_control_request(
        device,
        0x21u,
        0x0Bu,
        0u,
        interface_number,
        &status_trb_address))
    {
        return false;
    }

    return xhci_wait_hid_control_request(
        device,
        status_trb_address
    );
}

static bool xhci_prepare_hid_configuration(
    XHCI_DEVICE *device,
    const uint8_t *configuration,
    uint32_t length
)
{
    XHCI_CONFIGURATION_INFO info;
    XHCI_HID_INTERFACE hid;
    uint32_t i;

    if (device == 0)
    {
        kprintf("[HID_cfg device == 0!]");
        return false;
    }

    if (!device->allocated)
    {
        kprintf("[HID_cfg !device->allocated!]");
        return false;
    }

    if (!device->addressed)
    {
        kprintf("[HID_cfg !device->addressed!]");
        return false;
    }

    if (configuration == 0)
    {
        kprintf("[HID_cfg configuration == 0!]");
        return false;
    }

    if (length < 9u)
    {
        kprintf("[HID_cfg length < 9u!]");
        return false;
    }

    if (length > 0xFFFFu)
    {
        kprintf("[HID_cfg length > 0xFFFFu!]");
        return false;
    }

    xhci_zero(
        &info,
        sizeof(info)
    );

    if (!xhci_parse_configuration(
        configuration,
        (uint16_t)length,
        &info))
    {
        return false;
    }

    if (info.hid_interface_count == 0)
    {
        kprintf("[HID_cfg hid_interface_count == 0!]");
        return false;
    }

    if (info.hid_interface_count >
        XHCI_MAX_HID_INTERFACES)
    {
        kprintf("[HID_cfg count > XHCI_MAX_HID_INTERFACES!]");
        return false;
    }

    xhci_zero(
        &device->hid_configuration_info,
        sizeof(device->hid_configuration_info)
    );

    xhci_zero(
        device->hid_interfaces,
        sizeof(device->hid_interfaces)
    );

    xhci_zero(
        device->hid_endpoints,
        sizeof(device->hid_endpoints)
    );

    device->hid_interface_count = 0;

    device->hid_configuration_info.descriptor =
        info.descriptor;

    device->hid_configuration_info.total_hid_interfaces =
        info.hid_interface_count;

    for (i = 0;
         i < info.hid_interface_count;
         ++i)
    {
        XHCI_HID_INTERFACE_INFO *source;

        source =
            &info.hid_interfaces[i];

        if (source->interface_class !=
            XHCI_USB_CLASS_HID)
        {
            kprintf("[HID_cfg class invalid!]");
            return false;
        }

        if (source->interface_subclass !=
            XHCI_USB_HID_SUBCLASS_NONE &&
            source->interface_subclass !=
            XHCI_USB_HID_SUBCLASS_BOOT)
        {
            kprintf("[HID_cfg subclass invalid!]");
            return false;
        }

        if (source->interface_protocol != 0u &&
            source->interface_protocol !=
            XHCI_USB_HID_PROTOCOL_KEYBOARD &&
            source->interface_protocol !=
            XHCI_USB_HID_PROTOCOL_MOUSE)
        {
            kprintf("[HID_cfg protocol invalid!]");
            return false;
        }

        if (source->type ==
            XHCI_HID_DEVICE_NONE &&
            source->interface_protocol !=
            XHCI_USB_HID_PROTOCOL_NONE)
        {
            kprintf("[HID_cfg type unknown!]");
            return false;
        }

        if (source->interrupt_in_endpoint == 0)
        {
            kprintf("[HID_cfg interrupt IN missing!]");
            return false;
        }

        if (source->interrupt_in_max_packet == 0)
        {
            kprintf("[HID_cfg max packet zero!]");
            return false;
        }

        if (source->interrupt_in_interval == 0)
        {
            kprintf("[HID_cfg interval zero!]");
            return false;
        }

        if (source->interrupt_in_max_packet >
            XHCI_HID_REPORT_BUFFER_SIZE)
        {
            kprintf("[HID_cfg packet too large!]");
            return false;
        }

        device->hid_configuration_info.hid_interfaces[i] =
            *source;

        xhci_zero(
            &hid,
            sizeof(hid)
        );

        hid.interface_number =
            source->interface_number;

        hid.alternate_setting =
            source->alternate_setting;

        hid.interface_class =
            source->interface_class;

        hid.interface_subclass =
            source->interface_subclass;

        hid.interface_protocol =
            source->interface_protocol;

        hid.endpoint_count =
            source->endpoint_count;

        hid.interrupt_in_endpoint =
            source->interrupt_in_endpoint;

        hid.interrupt_in_max_packet =
            source->interrupt_in_max_packet;

        hid.interrupt_in_interval =
            source->interrupt_in_interval;

        hid.interrupt_out_endpoint =
            source->interrupt_out_endpoint;

        hid.interrupt_out_max_packet =
            source->interrupt_out_max_packet;

        hid.interrupt_out_interval =
            source->interrupt_out_interval;

        hid.type =
            source->type;

        if (!xhci_store_hid_interface(
            device,
            &hid))
        {
            kprintf("[HID_cfg store interface!]");
            return false;
        }
    }

    if (device->hid_interface_count !=
        info.hid_interface_count)
    {
        kprintf("[HID_cfg count mismatch!]");
        return false;
    }

    return true;
}

static bool xhci_prepare_hid_device(
    XHCI_DEVICE *device
)
{
    uint8_t *configuration;
    uint16_t length;
    uint16_t total_length;

    if (device == 0)
    {
        kprintf("[HID_prep device == 0!]");
        return false;
    }

    if (!device->allocated)
    {
        kprintf("[HID_prep !device->allocated!]");
        return false;
    }

    if (!device->addressed)
    {
        kprintf("[HID_prep !device->addressed!]");
        return false;
    }

    if (device->configuration_count == 0)
    {
        kprintf("[HID_prep device->configuration_count == 0!]");
        return false;
    }

    configuration = (uint8_t *)device->descriptor_buffer.address;

    if (configuration == 0)
    {
        kprintf("[HID_prep configuration == !]");
        return false;
    }

    if (device->descriptor_buffer.size < 9u)
    {
        kprintf("[HID_prep buffer.size < 9u!]");
        return false;
    }

    if (device->descriptor_buffer.size > 0xFFFFu)
        length = 0xFFFFu;
    else
        length = (uint16_t)device->descriptor_buffer.size;

    if (!xhci_get_configuration_descriptor(
        device->slot_id,
        0,
        configuration,
        length))
    {
        kprintf("[HID_prep !xhci_get_configuration_descriptor()!]");
        return false;
    }

    total_length = xhci_usb_le16(configuration + 2u);

    if (total_length < 9u)
    {
        kprintf("[HID_prep length < 9u!]");
        return false;
    }

    if (total_length > length)
    {
        kprintf("[HID_prep > length!]");
        return false;
    }

    return xhci_prepare_hid_configuration(
        device,
        configuration,
        total_length
    );
}

static bool xhci_initialize_hid_transfer_ring_at(
    XHCI_HID_ENDPOINT *endpoint
)
{
    uint8_t *ring;
    uint32_t link_offset;
    uint32_t *control;

    if (endpoint == 0)
        return false;

    if (endpoint->transfer_ring.address == 0)
        return false;

    ring =
    (uint8_t *)
    endpoint->transfer_ring.address;

    xhci_zero(
        ring,
        endpoint->transfer_ring.size
    );

    link_offset =
    (XHCI_HID_TRANSFER_RING_TRBS - 1u) *
    XHCI_TRB_SIZE;

    *(uint32_t *)(ring + link_offset + 0u) =
    (uint32_t)endpoint->transfer_ring.physical;

    *(uint32_t *)(ring + link_offset + 4u) =
    (uint32_t)(
        (uint64_t)
        endpoint->transfer_ring.physical >> 32
    );

    *(uint32_t *)(ring + link_offset + 8u) =
    0;

    control =
    (uint32_t *)(ring + link_offset + 12u);

    *control =
    (XHCI_TRB_TYPE_LINK <<
    XHCI_TRB_TYPE_SHIFT) |
    XHCI_TRB_LINK_TC |
    XHCI_TRB_CYCLE;

    endpoint->transfer_ring_enqueue =
    0;

    endpoint->transfer_ring_cycle =
    1u;

    endpoint->transfer_pending =
    false;

    endpoint->report_length =
    0;

    return true;
}

static bool xhci_allocate_hid_endpoints(
    XHCI_DEVICE *device
)
{
    XHCI_HID_INTERFACE_INFO *info;

    uint32_t i;
    uint32_t ring_size;
    uint32_t report_size;
    uint8_t endpoint_id;

    if (device == 0)
    {
        kprintf("[HID_alloc device == 0!]");
        return false;
    }

    if (!device->allocated)
    {
        kprintf("[HID_alloc !device->allocated!]");
        return false;
    }

    if (!device->addressed)
    {
        kprintf("[HID_alloc !device->addressed!]");
        return false;
    }

    if (device->hid_interface_count == 0)
    {
        kprintf("[HID_alloc device->hid_interface_count!]");
        return false;
    }

    if (device->hid_interface_count > XHCI_MAX_HID_INTERFACES)
    {
        kprintf("[HID_alloc  > XHCI_MAX_HID_INTERFACE!]");
        return false;
    }

    ring_size = XHCI_HID_TRANSFER_RING_TRBS * XHCI_TRB_SIZE;

    for (i = 0; i < device->hid_interface_count; ++i)
    {
        info = &device->hid_configuration_info.hid_interfaces[i];

        if (info->interrupt_in_endpoint == 0)
        {
            kprintf("[HID_alloc interrupt_in_endpoint == 0!]");
            return false;
        }

        if (info->interrupt_in_max_packet == 0)
        {
            kprintf("[HID_alloc interrupt_in_max_packet == 0!]");
            return false;
        }

        if (info->interrupt_in_interval == 0)
        {
            kprintf("[HID_alloc interrupt_in_interval == 0!]");
            return false;
        }

        endpoint_id = XHCI_EP_ID_FROM_ADDRESS(info->interrupt_in_endpoint);

        if (endpoint_id == 0)
        {
            kprintf("[HID_alloc endpoint_id == 0!]");
            return false;
        }

        if (endpoint_id == 0 || endpoint_id > XHCI_MAX_ENDPOINT_ID)
        {
            kprintf("[HID_alloc > XHCI_MAX_ENDPOINT_ID!]");
            return false;
        }

        xhci_zero(&device->hid_endpoints[i],  sizeof(device->hid_endpoints[i]));

        device->hid_endpoints[i].present = true;
        device->hid_endpoints[i].interface_number = info->interface_number;
        device->hid_endpoints[i].alternate_setting = info->alternate_setting;
        device->hid_endpoints[i].endpoint_address = info->interrupt_in_endpoint;
        device->hid_endpoints[i].endpoint_id = endpoint_id;
        device->hid_endpoints[i].max_packet_size = info->interrupt_in_max_packet;
        device->hid_endpoints[i].interval = info->interrupt_in_interval;
        device->hid_endpoints[i].type = info->type;

        if (!dma_alloc(
            ring_size,
            64u,
            &device->hid_endpoints[i].transfer_ring))
        {
            kprintf("[HID_alloc !dma_alloc.transfer_ring !]");
            return false;
        }

        report_size = info->interrupt_in_max_packet;

        if (report_size > XHCI_HID_REPORT_BUFFER_SIZE)
        {
            report_size = XHCI_HID_REPORT_BUFFER_SIZE;
        }

        if (report_size == 0)
        {
            kprintf("[HID_alloc report_size == 0!]");
            return false;
        }

        if (!dma_alloc(
            report_size,
            64u,
            &device->hid_endpoints[i].report_buffer))
        {
            kprintf("[HID_alloc !dma_alloc.report_buffer!]");
            return false;
        }

        xhci_zero(
            device->hid_endpoints[i].report_buffer.address,
            device->hid_endpoints[i].report_buffer.size
        );

        device->hid_endpoints[i].report_buffer_length =
            (uint16_t)report_size;

        if (!xhci_initialize_hid_transfer_ring_at(
            &device->hid_endpoints[i]))
        {
            kprintf("[HID_alloc !xhci_initialize_hid_transfer_ring_at()!]");
            return false;
        }
    }

    return true;
}

static bool xhci_configure_hid_endpoints(
    XHCI_DEVICE *device
)
{
    XHCI_CONFIGURATION_INFO info;
    uint64_t command_trb_address;
    uint32_t i;
    uint8_t configuration_value;

    if (device == 0)
    {
        kprintf("[_cfg_hid_end Error 0!]");
        return false;
    }

    if (!device->allocated)
    {
        kprintf("[_cfg_hid_end Error 1!]");
        return false;
    }

    if (!device->addressed)
    {
        kprintf("[_cfg_hid_end Error 2!]");
        return false;
    }

    if (device->hid_interface_count == 0)
    {
        kprintf("[_cfg_hid_end Error 3!]");
        return false;
    }

    if (device->hid_interface_count > XHCI_MAX_HID_INTERFACES)
    {
        kprintf("[_cfg_hid_end Error 4!]");
        return false;
    }

    configuration_value =
        device->hid_configuration_info
        .descriptor.bConfigurationValue;

    if (configuration_value == 0)
    {
        kprintf("[_cfg_hid_end Error 5!]");
        return false;
    }

    xhci_zero(
        &info,
        sizeof(info)
    );

    info.descriptor =
        device->hid_configuration_info
        .descriptor;

    info.hid_interface_count =
        device->hid_configuration_info
        .total_hid_interfaces;

    if (info.hid_interface_count == 0)
    {
        kprintf("[_cfg_hid_end Error 6!]");
        return false;
    }

    if (info.hid_interface_count > XHCI_MAX_HID_INTERFACES)
    {
        kprintf("[_cfg_hid_end Error 7!]");
        return false;
    }

    for (i = 0; i < info.hid_interface_count; ++i)
    {
        info.hid_interfaces[i] =
            device->hid_configuration_info
            .hid_interfaces[i];
    }

    if (!xhci_allocate_hid_endpoints(
        device))
    {
        kprintf("[_cfg_hid_end Error 8!]");
        return false;
    }

    if (!xhci_initialize_hid_endpoint_contexts(
        device,
        device->hid_interface_count))
    {
        kprintf("[_cfg_hid_end Error 9!]");
        return false;
    }

    if (!xhci_submit_configure_endpoint_command(
        device,
        &command_trb_address))
    {
        kprintf("[_cfg_hid_end Error A!]");
        return false;
    }

    if (!xhci_wait_configure_endpoint(
        device,
        command_trb_address))
    {
        kprintf("[_cfg_hid_end Error B!]");
        return false;
    }

    if (!xhci_set_configuration(
        device,
        configuration_value))
    {
        kprintf("[_cfg_hid_end Error C!]");
        return false;
    }

    if (!xhci_resolve_hid_report_types(
        device,
        &info))
    {
        kprintf("[HID report resolve!]");
        return false;
    }

    device->hid_configuration_info
        .total_hid_interfaces =
        info.hid_interface_count;

    for (i = 0;
         i < info.hid_interface_count;
         ++i)
    {
        device->hid_configuration_info
            .hid_interfaces[i] =
            info.hid_interfaces[i];

        if (!device->hid_endpoints[i].present)
        {
            kprintf("[_cfg_hid_end Error E!]");
            return false;
        }

        device->hid_interfaces[i].type =
            info.hid_interfaces[i].type;

        device->hid_endpoints[i].type =
            info.hid_interfaces[i].type;

        if (device->hid_interfaces[i].interface_subclass ==
            XHCI_USB_HID_SUBCLASS_BOOT)
        {
            if (!xhci_set_hid_boot_protocol_interface(
                device,
                device->hid_interfaces[i].interface_number,
                device->hid_interfaces[i].type))
            {
                kprintf("[_cfg_hid_end Error F!]");
                return false;
            }
        }

        device->hid_endpoints[i].configured =
            true;
    }

    device->configuration_value =
        configuration_value;

    device->configured =
        true;

    return true;
}

bool xhci_configure_hid_device(  // NOTE: used in xhci_configure_device()
    XHCI_DEVICE *device
)
{
    if (device == 0)
    {
        kprintf("[HID device == 0!]");
        return false;
    }

    if (!device->allocated)
    {
        kprintf("[HID !device->allocated!]");
        return false;
    }

    if (!device->addressed)
    {
        kprintf("[HID !device->addressed!]");
        return false;
    }

    if (!xhci_prepare_hid_device(device))
    {
        kprintf("[HID !xhci_prepare_hid_device(device)!]");
        return false;
    }

    if (device->hid_interface_count == 0)
    {
        kprintf("[HID device->hid_interface_count == 0!]");
        return false;
    }

    if (device->hid_interface_count > XHCI_MAX_HID_INTERFACES)
    {
        kprintf("[HID > XHCI_MAX_HID_INTERFACES!]");
        return false;
    }

    return xhci_configure_hid_endpoints(device);
}

static bool xhci_get_hid_keyboard_report_at(
    uint8_t slot_id,
    uint32_t hid_index,
    XHCI_HID_KEYBOARD_REPORT *report
)
{
    XHCI_DEVICE *device;
    XHCI_HID_ENDPOINT *endpoint;
    uint8_t *source;
    uint32_t offset;

    if (report == 0)
        return false;

    if (slot_id == 0)
        return false;

    if (slot_id > xhci_controller.max_slots)
        return false;

    device =
        &xhci_controller.devices[
            slot_id - 1u
        ];

    if (!device->allocated)
        return false;

    if (hid_index >=
        device->hid_interface_count)
    {
        return false;
    }

    endpoint =
        &device->hid_endpoints[hid_index];

    if (!endpoint->present)
        return false;

    if (!endpoint->configured)
        return false;

    if (endpoint->type !=
        XHCI_HID_DEVICE_KEYBOARD)
    {
        return false;
    }

    if (endpoint->report_length < 8u)
        return false;

    source =
        (uint8_t *)
        endpoint->report_buffer.address;

    if (source == 0)
        return false;

    offset = 0;


    // TODO: That is a runtime heuristic rather than using the descriptor's Report ID.
    // P6 descriptor explicitly contains 85 01, so eventually we should make Report ID a stored property of the HID interface instead of guessing from the first data byte...
    if (source[0] == 0x01u)
    {
        if (endpoint->report_length < 9u)
            return false;

        offset = 1u;
    }

    report->modifiers =
        source[offset + 0u];

    report->reserved =
        source[offset + 1u];

    report->keys[0] =
        source[offset + 2u];

    report->keys[1] =
        source[offset + 3u];

    report->keys[2] =
        source[offset + 4u];

    report->keys[3] =
        source[offset + 5u];

    report->keys[4] =
        source[offset + 6u];

    report->keys[5] =
        source[offset + 7u];

    return true;
}

static bool xhci_get_hid_mouse_report_at(
    uint8_t slot_id,
    uint32_t hid_index,
    XHCI_HID_MOUSE_REPORT *report
)
{
    XHCI_DEVICE *device;
    XHCI_HID_ENDPOINT *endpoint;
    uint8_t *source;

    if (report == 0)
        return false;

    if (slot_id == 0)
        return false;

    if (slot_id > xhci_controller.max_slots)
        return false;

    device =
    &xhci_controller.devices[
        slot_id - 1u
    ];

    if (!device->allocated)
        return false;

    if (hid_index >=
        device->hid_interface_count)
    {
        return false;
    }

    endpoint =
    &device->hid_endpoints[hid_index];

    if (!endpoint->present)
        return false;

    if (!endpoint->configured)
        return false;

    if (endpoint->type !=
        XHCI_HID_DEVICE_MOUSE)
    {
        return false;
    }

    if (endpoint->report_length < 3u)
        return false;

    source =
    (uint8_t *)
    endpoint->report_buffer.address;

    if (source == 0)
        return false;

    report->buttons = source[0];
    report->x = (int8_t)source[1];
    report->y = (int8_t)source[2];
    report->wheel = 0;

    if (endpoint->report_length >= 4u)
        report->wheel = (int8_t)source[3];

    return true;
}

static void xhci_hid_transfer_ring_advance_at(
    XHCI_HID_ENDPOINT *endpoint
)
{
    uint8_t *ring;
    uint32_t link_offset;
    uint32_t *control;

    if (endpoint == 0)
        return;

    if (endpoint->transfer_ring.address == 0)
        return;

    if (endpoint->transfer_ring_enqueue >=
        XHCI_HID_TRANSFER_RING_TRBS - 2u)
    {
        ring =
            (uint8_t *)
            endpoint->transfer_ring.address;

        link_offset =
            (XHCI_HID_TRANSFER_RING_TRBS - 1u) *
            XHCI_TRB_SIZE;

        control =
            (uint32_t *)(
                ring +
                link_offset +
                12u
            );

        *control =
            (*control &
             ~XHCI_TRB_CYCLE) |
            (endpoint->transfer_ring_cycle &
             XHCI_TRB_CYCLE);

        endpoint->transfer_ring_cycle ^=
            1u;

        endpoint->transfer_ring_enqueue =
            0;
    }
    else
    {
        ++endpoint->transfer_ring_enqueue;
    }
}

static bool xhci_submit_hid_interrupt_in_at(
    XHCI_DEVICE *device,
    uint32_t hid_index
)
{
    XHCI_HID_ENDPOINT *endpoint;

    uint8_t *ring;

    uint32_t index;
    uint32_t offset;
    uint32_t length;
    uint32_t control;
    uint32_t doorbell_offset;

    uint64_t buffer;

    if (device == 0)
        return false;

    if (hid_index >=
        device->hid_interface_count)
    {
        return false;
    }

    if (hid_index >=
        XHCI_MAX_HID_INTERFACES)
    {
        return false;
    }

    endpoint =
        &device->hid_endpoints[hid_index];

    if (!endpoint->present)
        return false;

    if (!endpoint->configured)
        return false;

    if (endpoint->transfer_pending)
        return false;

    ring =
        (uint8_t *)
        endpoint->transfer_ring.address;

    if (ring == 0)
        return false;

    if (endpoint->report_buffer.address == 0)
        return false;

    index =
        endpoint->transfer_ring_enqueue;

    if (index >=
        XHCI_HID_TRANSFER_RING_TRBS - 1u)
    {
        return false;
    }

    length =
        endpoint->report_buffer_length;

    if (length == 0)
        return false;

    offset =
        index *
        XHCI_TRB_SIZE;

    buffer =
        (uint64_t)
        endpoint->report_buffer.physical;

    *(uint32_t *)(ring + offset + 0u) =
        (uint32_t)buffer;

    *(uint32_t *)(ring + offset + 4u) =
        (uint32_t)(buffer >> 32);

    *(uint32_t *)(ring + offset + 8u) =
        length;

    control =
        (XHCI_TRB_TYPE_NORMAL <<
         XHCI_TRB_TYPE_SHIFT) |
        XHCI_TRB_NORMAL_IOC |
        XHCI_TRB_NORMAL_ISP;

    *(uint32_t *)(ring + offset + 12u) =
        control;

    *(volatile uint32_t *)(ring + offset + 12u) =
        control |
        (endpoint->transfer_ring_cycle &
         XHCI_TRB_CYCLE);

    endpoint->transfer_pending =
        true;

    xhci_hid_transfer_ring_advance_at(
        endpoint
    );

    doorbell_offset =
        xhci_controller.dboff +
        ((uint32_t)device->slot_id * 4u);

    if (!xhci_range_valid(
        doorbell_offset,
        sizeof(uint32_t)))
    {
        endpoint->transfer_pending =
            false;

        return false;
    }

    *(volatile uint32_t *)(
        xhci_controller.mmio +
        doorbell_offset
    ) =
        endpoint->endpoint_id;

    return true;
}

static bool xhci_consume_hid_transfer_event_at(
    XHCI_DEVICE *device,
    uint32_t hid_index,
    const XHCI_EVENT *event
)
{
    XHCI_HID_ENDPOINT *endpoint;
    uint32_t residual;
    uint32_t length;

    if (device == 0)
        return false;

    if (event == 0)
        return false;

    if (hid_index >=
        device->hid_interface_count)
    {
        return false;
    }

    if (hid_index >=
        XHCI_MAX_HID_INTERFACES)
    {
        return false;
    }

    endpoint =
        &device->hid_endpoints[hid_index];

    if (!endpoint->present)
        return false;

    if (event->type !=
        XHCI_TRB_TYPE_TRANSFER_EVENT)
    {
        return false;
    }

    if (event->slot_id !=
        device->slot_id)
    {
        return false;
    }

    if (event->endpoint_id !=
        endpoint->endpoint_id)
    {
        return false;
    }

    if (!endpoint->transfer_pending)
        return false;

    endpoint->transfer_pending =
        false;

    endpoint->report_length =
        0;

    if (event->completion_code !=
        XHCI_COMPLETION_SUCCESS &&
        event->completion_code !=
        XHCI_COMPLETION_SHORT_PACKET)
    {
        return false;
    }

    residual =
        event->transfer_length;

    if (residual >
        endpoint->report_buffer_length)
    {
        return false;
    }

    length =
        endpoint->report_buffer_length -
        residual;

    endpoint->report_length =
        (uint16_t)length;

    return true;
}

static bool xhci_find_hid_endpoint_index(
    XHCI_DEVICE *device,
    uint8_t endpoint_id,
    uint8_t *hid_index
)
{
    uint8_t i;

    if (device == 0)
        return false;

    if (hid_index == 0)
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
             if (!device->hid_endpoints[i].present)
                 continue;

             if (device->hid_endpoints[i].endpoint_id ==
                 endpoint_id)
             {
                 *hid_index = i;
                 return true;
             }
         }

         return false;
}

static void xhci_dispatch_transfer_event(
    const XHCI_EVENT *event
)
{
    XHCI_DEVICE *device;
    XHCI_HID_ENDPOINT *endpoint;

    uint8_t hid_index;

    if (event == 0)
        return;

    if (event->slot_id == 0)
        return;

    if (event->slot_id >
        xhci_controller.max_slots)
    {
        return;
    }

    device =
        &xhci_controller.devices[
            event->slot_id - 1u
        ];

    if (!device->allocated)
        return;

    if (!device->configured)
        return;

    if (device->is_hub &&
        device->hub_endpoint.present &&
        event->endpoint_id ==
        device->hub_endpoint.endpoint_id)
    {
        (void)xhci_consume_hub_transfer_event(
            device,
            event
        );

        return;
    }

    if (!xhci_find_hid_endpoint_index(
            device,
            event->endpoint_id,
            &hid_index))
    {
        return;
    }

    endpoint =
        &device->hid_endpoints[hid_index];

    if (!xhci_consume_hid_transfer_event_at(
            device,
            hid_index,
            event))
    {
        kprintf(
            "[HID EVT consume FAIL slot=%u ep=%u idx=%u]",
            event->slot_id,
            event->endpoint_id,
            hid_index
        );

        return;
    }

    if (endpoint->report_length == 0)
        return;

    switch (endpoint->type)
    {
        case XHCI_HID_DEVICE_KEYBOARD:
        {
            XHCI_HID_KEYBOARD_REPORT report;

            if (xhci_get_hid_keyboard_report_at(
                    event->slot_id,
                    hid_index,
                    &report))
            {
                keyboard_process_hid_report(
                    &report
                );
            }

            break;
        }

        case XHCI_HID_DEVICE_MOUSE:
        {
            XHCI_HID_MOUSE_REPORT report;

            if (xhci_get_hid_mouse_report_at(
                    event->slot_id,
                    hid_index,
                    &report))
            {
                mouse_process_hid_report(
                    &report
                );
            }

            break;
        }

        default:
            break;
    }
}

static void xhci_dispatch_event(
    const XHCI_EVENT *event
)
{
    if (event == 0)
        return;

    switch (event->type)
    {
        case XHCI_TRB_TYPE_TRANSFER_EVENT:
            xhci_dispatch_transfer_event(event);
            break;

        case XHCI_TRB_TYPE_COMMAND_COMPLETION:

            // TODO?

            break;

        case XHCI_TRB_TYPE_PORT_STATUS_CHANGE_EVENT:

            // TODO Hot-plug / disconnect handling can be added later.

            break;

        default:
            break;
    }
}

static void xhci_submit_pending_hid_transfers(void)
{
    uint32_t slot_index;
    uint32_t hid_index;

    for (slot_index = 0;
         slot_index < xhci_controller.max_slots;
         ++slot_index)
    {
        XHCI_DEVICE *device =
            &xhci_controller.devices[slot_index];

        if (!device->allocated)
            continue;

        if (!device->configured)
            continue;

        if (device->hid_interface_count >
            XHCI_MAX_HID_INTERFACES)
        {
            continue;
        }

        for (hid_index = 0;
             hid_index < device->hid_interface_count;
             ++hid_index)
        {
            XHCI_HID_ENDPOINT *endpoint =
                &device->hid_endpoints[hid_index];

            if (!endpoint->present)
                continue;

            if (!endpoint->configured)
                continue;

            if (endpoint->transfer_pending)
                continue;

            if (!xhci_submit_hid_interrupt_in_at(
                    device,
                    hid_index))
            {
                if (endpoint->endpoint_address == 0x82u)
                {
                    kprintf(
                        "[HID KBD SUBMIT FAIL slot=%u idx=%u eid=%u]",
                        device->slot_id,
                        hid_index,
                        endpoint->endpoint_id
                    );
                }
            }
        }
    }
}

static void xhci_submit_pending_hub_transfers(void)
{
    uint32_t slot_index;

    for (slot_index = 0;
         slot_index < xhci_controller.max_slots;
         ++slot_index)
    {
        XHCI_DEVICE *device =
            &xhci_controller.devices[
                slot_index
            ];

        if (!device->allocated)
            continue;

        if (!device->configured)
            continue;

        if (!device->is_hub)
            continue;

        if (!device->hub_endpoint.present)
            continue;

        if (!device->hub_endpoint.configured)
            continue;

        if (device->hub_endpoint.transfer_pending)
            continue;

        if (device->hub_endpoint.change_pending)
            continue;

        if (!xhci_submit_hub_interrupt_in(device))
        {
            kprintf(
                "[HUB SUBMIT FAIL slot=%u eid=%u]",
                device->slot_id,
                device->hub_endpoint.endpoint_id
            );
        }
    }
}

void xhci_poll(void)
{
    XHCI_EVENT event;

    xhci_drain_events();

    while (xhci_event_queue_remove_at(0, &event))
    {
        xhci_dispatch_event(&event);
    }

    xhci_submit_pending_hub_transfers();
    xhci_submit_pending_hid_transfers();
}

XHCI_DEVICE *xhci_get_device(uint8_t slot_id) // NOTE: used in usb_record_hid_devices()
{
    if (slot_id == 0)                                       return 0;
    if (slot_id > xhci_controller.max_slots)                return 0;
    if (!xhci_controller.running)                           return 0;
    if (!xhci_controller.devices[slot_id - 1u].allocated)   return 0;

    return &xhci_controller.devices[slot_id - 1u];
}

bool xhci_configure_device(uint8_t slot_id) // NOTE: used in usb_enumerate_device()
{
    XHCI_DEVICE *device;

    if (slot_id == 0)
    {
        kprintf("[CFG slot_id == 0!]");
        return false;
    }

    if (slot_id > xhci_controller.max_slots)
    {
        kprintf("[CFG slot_id > xhci_controller.max_slots!]");
        return false;
    }

    if (!xhci_controller.running)
    {
        kprintf("[CFG !xhci_controller.running!]");
        return false;
    }

    device = &xhci_controller.devices[slot_id - 1u];

    if (!device->allocated)
    {
        kprintf("[CFG !device->allocated!]");
        return false;
    }

    if (!device->addressed)
    {
        kprintf("[CFG !device->addressed!]");
        return false;
    }

    return xhci_configure_hid_device(device);
}

bool xhci_get_port_state(   // NOTE: used in usb_enumerate_device()
    uint8_t port_id,
    XHCI_PORT_STATE *port
)
{
    if (port == 0)
        return false;

    return xhci_get_port(
        port_id,
        port
    );
}

uint8_t xhci_get_port_count(void)   // NOTE: used in usb_init()
{
    return xhci_controller.max_ports;
}

static uint32_t xhci_portsc_neutral(
    uint32_t status
)
{
    uint32_t value;

    value = 0;

    value |= status & XHCI_PORTSC_RW_MASK;

    return value;
}

bool xhci_reset_port(uint8_t port_id)
{
    uint32_t offset;
    uint32_t status;
    uint32_t write_value;
    uint32_t i;
    uint8_t speed;
    bool superspeed;
    XHCI_PORT_STATE port_state;

    if (port_id == 0 || port_id > xhci_controller.max_ports)
    {
        kprintf("xhci_reset_ ERROR 0 !");
        return false;
    }

    offset = xhci_portsc_offset(port_id);

    if (!xhci_read32_checked(offset, &status))
    {
        kprintf("xhci_reset_ ERROR 1 !");
        return false;
    }

    if ((status & XHCI_PORTSC_CCS) == 0)
    {
        kprintf("xhci_reset_ ERROR 2 !");
        return false;
    }

    speed = xhci_port_speed(status);

    if (xhci_controller.port_protocol[port_id] == XHCI_PORT_PROTOCOL_USB3)
    {
        superspeed = true;
    }
    else if (xhci_controller.port_protocol[port_id] == XHCI_PORT_PROTOCOL_USB2)
    {
        superspeed = false;
    }
    else
    {
        superspeed = (speed == XHCI_PORT_SPEED_SUPER || speed == XHCI_PORT_SPEED_SUPER_PLUS);
    }

    write_value = xhci_portsc_neutral(status);
    write_value |= status & (XHCI_PORTSC_WRC | XHCI_PORTSC_PRC);

    if ((status & (XHCI_PORTSC_WRC | XHCI_PORTSC_PRC)) != 0)
    {
        if (!xhci_write32_checked(offset, write_value))
        {
            kprintf("xhci_reset_ ERROR 4 !");
            return false;
        }
    }

    write_value = xhci_portsc_neutral(status);
    write_value |= superspeed ? XHCI_PORTSC_WPR : XHCI_PORTSC_PR;

    if (!xhci_write32_checked(offset, write_value))
    {
        kprintf("xhci_reset_ ERROR 5 !");
        return false;
    }

    for (i = 0; i < XHCI_PORT_RESET_TIMEOUT_LOOPS; ++i)
    {
        xhci_delay_1ms();

        if (!xhci_read32_checked(offset, &status))
        {
            kprintf("xhci_reset_ ERROR 6 !");
            return false;
        }

        if (superspeed)
        {
            if ((status & XHCI_PORTSC_WPR) == 0 && (status & XHCI_PORTSC_WRC) != 0)
                break;
        }
        else
        {
            if ((status & XHCI_PORTSC_PR) == 0)
                break;
        }
    }

    if (superspeed)
    {
        if ((status & XHCI_PORTSC_WPR) != 0 || (status & XHCI_PORTSC_WRC) == 0)
        {
            kprintf("xhci_reset_ ERROR 7 !");
            return false;
        }
    }
    else
    {
        if ((status & XHCI_PORTSC_PR) != 0)
        {
            kprintf("xhci_reset_ ERROR 8 !");
            return false;
        }
    }

    xhci_update_port_state(port_id, status, &port_state);

    if ((status & XHCI_PORTSC_CCS) == 0 || (status & XHCI_PORTSC_PED) == 0 || xhci_port_speed(status) == XHCI_PORT_SPEED_UNKNOWN)
    {
        kprintf("xhci_reset_ ERROR 9 !");
        return false;
    }

    write_value = xhci_portsc_neutral(status);
    write_value |= status & (XHCI_PORTSC_WRC | XHCI_PORTSC_PRC);

    if ((status & (XHCI_PORTSC_WRC | XHCI_PORTSC_PRC)) != 0)
    {
        if (!xhci_write32_checked(offset, write_value))
        {
            kprintf("xhci_reset_ ERROR A !");
            return false;
        }
    }

    for (i = 0; i < XHCI_PORT_RESET_DELAY_LOOPS; ++i)
        xhci_delay_1ms();

    if (!xhci_read32_checked(offset, &status))
    {
        kprintf("xhci_reset_ ERROR B !");
        return false;
    }

    xhci_update_port_state(port_id, status, &port_state);

    if ((status & XHCI_PORTSC_CCS) == 0 || (status & XHCI_PORTSC_PED) == 0 || xhci_port_speed(status) == XHCI_PORT_SPEED_UNKNOWN)
    {
        kprintf("xhci_reset_ ERROR C !");
        return false;
    }

    return true;
}

static bool xhci_initialize_hub_context(
    XHCI_DEVICE *device
)
{
    uint8_t *input;
    uint32_t *control;
    uint32_t *slot;
    uint32_t *endpoint;

    uint32_t context_entries;
    uint8_t endpoint_id;
    uint8_t interval;
    uint32_t max_packet_size;
    uint64_t dequeue;

    if (device == 0)
        return false;

    if (!device->allocated ||
        !device->addressed ||
        !device->is_hub ||
        !device->hub_endpoint.present ||
        device->hub_port_count == 0)
    {
        return false;
    }

    endpoint_id = device->hub_endpoint.endpoint_id;

    if (endpoint_id == 0 ||
        endpoint_id > XHCI_MAX_ENDPOINT_ID)
    {
        return false;
    }

    input = (uint8_t *)device->input_context.address;

    if (input == 0 ||
        device->input_context.physical == 0)
    {
        return false;
    }

    xhci_zero_context_array(
        input,
        XHCI_INPUT_CONTEXT_CONTEXTS
    );

    control = (uint32_t *)input;

    control[0] = 0;
    control[1] =
    XHCI_INPUT_CONTROL_ADD_SLOT |
    (1u << endpoint_id);

    slot =
    (uint32_t *)(
        input + xhci_controller.context_size
    );

    slot[0] =
    device->route_string &
    XHCI_SLOT_CONTEXT_ROUTE_STRING_MASK;

    slot[0] |=
    ((uint32_t)device->speed <<
    XHCI_SLOT_CONTEXT_SPEED_SHIFT) &
    XHCI_SLOT_CONTEXT_SPEED_MASK;

    slot[0] |= XHCI_SLOT_CONTEXT_HUB;

    if (device->hub_multi_tt)
        slot[0] |= XHCI_SLOT_CONTEXT_MTT;

    context_entries = endpoint_id;

    slot[0] |=
    (context_entries <<
    XHCI_SLOT_CONTEXT_CONTEXT_ENTRIES_SHIFT) &
    XHCI_SLOT_CONTEXT_CONTEXT_ENTRIES_MASK;

    slot[1] =
    ((uint32_t)device->root_port_id <<
    XHCI_SLOT_CONTEXT_ROOT_HUB_PORT_SHIFT) &
    XHCI_SLOT_CONTEXT_ROOT_HUB_PORT_MASK;

    slot[1] |=
    ((uint32_t)device->hub_port_count <<
    XHCI_SLOT_CONTEXT_NUMBER_OF_PORTS_SHIFT) &
    XHCI_SLOT_CONTEXT_NUMBER_OF_PORTS_MASK;

    xhci_fill_slot_topology_context(device, slot);

    endpoint =
    (uint32_t *)(
        input +
        ((uint32_t)(endpoint_id + 1u) *
        xhci_controller.context_size)
    );

    interval =
    xhci_hid_interval(
        device,
        device->hub_endpoint.interval
    );

    if (interval == 0)
        return false;

    max_packet_size =
    device->hub_endpoint.max_packet_size;

    if (max_packet_size == 0)
        return false;

    endpoint[0] =
    ((uint32_t)interval <<
    XHCI_EP_CONTEXT_INTERVAL_SHIFT) &
    XHCI_EP_CONTEXT_INTERVAL_MASK;

    endpoint[1] =
    3u << XHCI_EP_CONTEXT_ERROR_COUNT_SHIFT;

    endpoint[1] |=
    XHCI_EP_CONTEXT_TYPE_INTERRUPT_IN <<
    XHCI_EP_CONTEXT_TYPE_SHIFT;

    endpoint[1] |=
    (max_packet_size <<
    XHCI_EP_CONTEXT_MAX_PACKET_SHIFT) &
    XHCI_EP_CONTEXT_MAX_PACKET_MASK;

    dequeue =
    (uint64_t)device->hub_endpoint.transfer_ring.physical;

    if (dequeue == 0)
        return false;

    dequeue &= ~0x0Full;
    dequeue |= XHCI_EP_CONTEXT_DEQUEUE_DCS;

    endpoint[2] = (uint32_t)dequeue;
    endpoint[3] = (uint32_t)(dequeue >> 32);

    endpoint[4] =
    ((uint32_t)device->hub_endpoint.change_bitmap_length) |
    ((uint32_t)device->hub_endpoint.change_bitmap_length
    << 16);

    return true;
}

static bool xhci_configure_hub_context(
    XHCI_DEVICE *device
)
{
    XHCI_EVENT event;
    XHCI_EVENT_MATCH match;
    uint64_t command_trb_address;
    uint32_t i;

    if (device == 0)
        return false;

    if (!device->allocated)
        return false;

    if (!device->addressed)
        return false;

    if (!device->is_hub)
        return false;

    if (!device->hub_endpoint.present)
        return false;

    if (device->hub_port_count == 0)
        return false;

    if (!xhci_initialize_hub_context(
        device))
    {
        return false;
    }

    if (!xhci_submit_configure_endpoint_command(
        device,
        &command_trb_address))
    {
        return false;
    }

    match.type =
        XHCI_TRB_TYPE_COMMAND_COMPLETION;

    match.slot_id =
        device->slot_id;

    match.endpoint_id = 0;

    match.parameter =
        command_trb_address;

    match.match_type = true;
    match.match_slot_id = true;
    match.match_endpoint_id = false;
    match.match_parameter = true;

    for (i = 0;
         i < XHCI_TIMEOUT;
         ++i)
    {
        xhci_drain_events();

        if (!xhci_event_queue_take_matching(
            &match,
            &event))
        {
            xhci_delay_1ms();
            continue;
        }

        if (event.completion_code !=
            XHCI_COMPLETION_SUCCESS)
        {
            kprintf(
                "[HUB CFG END cc=%u slot=%u]",
                event.completion_code,
                device->slot_id
            );

            return false;
        }

        return true;
    }

    kprintf(
        "[HUB CFG END TIMEOUT slot=%u]",
        device->slot_id
    );

    return false;
}

static bool xhci_submit_hub_get_status(
    XHCI_DEVICE *device,
    uint8_t port_id,
    uint64_t *status_trb_address
)
{
    uint8_t *setup;
    uint8_t *data;
    uint8_t *status;

    uint32_t setup_index;
    uint32_t data_index;
    uint32_t status_index;

    uint32_t setup_control;
    uint32_t data_control;
    uint32_t status_control;

    uint32_t td_size;
    uint64_t buffer_address;
    uint64_t boundary_end;

    if (device == 0)
        return false;

    if (status_trb_address == 0)
        return false;

    if (!device->is_hub)
        return false;

    if (port_id == 0 ||
        port_id > device->hub_port_count)
        return false;

    if (device->descriptor_buffer.address == 0)
    {
        if (!dma_alloc(
            4096u,
            64u,
            &device->descriptor_buffer))
        {
            return false;
        }
    }

    xhci_zero(
        device->descriptor_buffer.address,
        device->descriptor_buffer.size
    );

    setup_index =
        device->ep0_ring_enqueue;

    if (!xhci_ep0_get_trb(
        device,
        setup_index,
        &setup))
    {
        return false;
    }

    *(uint32_t *)(setup + 0u) =
        USB_REQUEST_TYPE_HUB_GET_STATUS |
        (USB_REQUEST_GET_STATUS << 8);

    *(uint32_t *)(setup + 4u) =
        (uint32_t)port_id |
        (4u << 16);

    *(uint32_t *)(setup + 8u) = 8u;

    setup_control =
        (XHCI_TRB_TYPE_SETUP_STAGE <<
        XHCI_TRB_TYPE_SHIFT) |
        (1u << 6) |
        (3u << 16) |
        device->ep0_ring_cycle;

    *(volatile uint32_t *)(setup + 12u) =
        setup_control;

    __asm__ volatile("" ::: "memory");

    xhci_ep0_ring_advance(device);

    data_index =
        device->ep0_ring_enqueue;

    if (!xhci_ep0_get_trb(
        device,
        data_index,
        &data))
    {
        return false;
    }

    buffer_address =
        (uint64_t)
        device->descriptor_buffer.physical;

    boundary_end =
        (buffer_address & ~0xFFFFull) +
        0x10000ull;

    if (buffer_address + 4u > boundary_end)
        return false;

    *(uint32_t *)(data + 0u) =
        (uint32_t)buffer_address;

    *(uint32_t *)(data + 4u) =
        (uint32_t)(buffer_address >> 32);

    *(uint32_t *)(data + 8u) =
        4u;

    td_size =
        ((4u +
         (uint32_t)device->max_packet_size0 - 1u) /
         (uint32_t)device->max_packet_size0);

    if (td_size != 0)
        --td_size;

    data_control =
        (XHCI_TRB_TYPE_DATA_STAGE <<
        XHCI_TRB_TYPE_SHIFT) |
        (td_size << 17) |
        (1u << 16) |
        (1u << 2) |
        device->ep0_ring_cycle;

    *(volatile uint32_t *)(data + 12u) =
        data_control;

    __asm__ volatile("" ::: "memory");

    xhci_ep0_ring_advance(device);

    status_index =
        device->ep0_ring_enqueue;

    if (!xhci_ep0_get_trb(
        device,
        status_index,
        &status))
    {
        return false;
    }

    *(uint32_t *)(status + 0u) = 0;
    *(uint32_t *)(status + 4u) = 0;
    *(uint32_t *)(status + 8u) = 0;

    status_control =
        (XHCI_TRB_TYPE_STATUS_STAGE <<
        XHCI_TRB_TYPE_SHIFT) |
        (1u << 5) |
        device->ep0_ring_cycle;

    *(volatile uint32_t *)(status + 12u) =
        status_control;

    __asm__ volatile("" ::: "memory");

    *status_trb_address =
        (uint64_t)
        device->ep0_ring.physical +
        ((uint64_t)status_index *
        XHCI_TRB_SIZE);

    xhci_ep0_ring_advance(device);

    __asm__ volatile("" ::: "memory");

    return xhci_ring_ep0_doorbell(
        device->slot_id
    );
}

//TODO
bool xhci_hub_get_port_state(
    uint8_t hub_slot_id,
    uint8_t port_id,
    XHCI_HUB_PORT_STATE *state
)
{
    XHCI_DEVICE *device;
    uint64_t status_trb_address;
    uint8_t *buffer;
    uint16_t status;
    uint16_t change;
    bool low_speed;
    bool high_speed;

    if (state == 0)
        return false;

    xhci_zero(state, sizeof(*state));

    state->speed = XHCI_PORT_SPEED_UNKNOWN;

    if (hub_slot_id == 0 ||
        hub_slot_id > xhci_controller.max_slots)
    {
        return false;
    }

    device =
        &xhci_controller.devices[hub_slot_id - 1u];

    if (!device->allocated ||
        !device->addressed ||
        !device->is_hub)
    {
        return false;
    }

    if (port_id == 0 ||
        port_id > device->hub_port_count)
    {
        return false;
    }

    /*
     * USB 3 hub port status has a different layout from USB 2.
     *
     * USB 3 downstream enumeration is not implemented in this
     * code path. Reject it explicitly rather than interpreting
     * USB 3 status bits as USB 2 speed flags.
     *
     * This does not prevent directly connected SuperSpeed
     * devices from being handled through the xHCI root ports.
     */
    if (device->speed == XHCI_PORT_SPEED_SUPER ||
        device->speed == XHCI_PORT_SPEED_SUPER_PLUS)
    {
        kprintf(
            "[HUB USB3 PORT UNSUPPORTED s=%u p=%u]",
            hub_slot_id,
            port_id
        );

        return false;
    }

    /*
     * Only USB 2 Full-Speed and High-Speed hubs are supported
     * by the port-status decoding below.
     */
    // BUG ! TODO fix; we need USB 3 hub support!
    if (device->speed != XHCI_PORT_SPEED_FULL &&
        device->speed != XHCI_PORT_SPEED_HIGH)
    {

        /* TODO
        bool superspeed_hub;

        superspeed_hub =
        device->speed == XHCI_PORT_SPEED_SUPER ||
        device->speed == XHCI_PORT_SPEED_SUPER_PLUS;

        state->connected =
        (status & USB_HUB_PORT_CONNECTION) != 0;

        state->enabled =
        (status & USB_HUB_PORT_ENABLE) != 0;

        state->resetting =
        (status & USB_HUB_PORT_RESET) != 0;

        if (superspeed_hub)
        {
            state->powered =
            (status & USB_SS_HUB_PORT_POWER) != 0;

            if (!state->connected || !state->enabled)
            {
                state->speed = XHCI_PORT_SPEED_UNKNOWN;
                return true;
            }

            if (((status & USB_SS_HUB_PORT_SPEED_MASK) >>
                USB_SS_HUB_PORT_SPEED_SHIFT) == 0u)
            {
                state->speed = XHCI_PORT_SPEED_SUPER;
                return true;
            }

            state->speed = XHCI_PORT_SPEED_UNKNOWN;
            return false;
        }

        state->powered =
        (status & USB_HUB_PORT_POWER) != 0;

        if (!state->connected)
        {
            state->speed = XHCI_PORT_SPEED_UNKNOWN;
            return true;
        }


        NOTE: also fix xhci_hub_power_port()
        The function must distinguish USB 2 and SuperSpeed hubs.
        - USB 2: retain your existing wHubCharacteristics interpretation, including the no-power-switching case.
        - SuperSpeed: use the SuperSpeed descriptor's power-switching characteristics and the SuperSpeed port-power request.
        - Respect bPwrOn2PwrGood in both cases.
        There is one additional defect in xhci_configure_hub(): you currently assign hub_power_on_delay only inside the USB 2 descriptor branch.
        The SuperSpeed descriptor also contains bPwrOn2PwrGood at byte offset 5, so the SS branch must populate it too.

        */



        //TODO
        kprintf(
            "[HUB UNKNOWN GENERATION s=%u speed=%u]",
            hub_slot_id,
            device->speed
        );

        return false;
    }

    if (!xhci_submit_hub_get_status(
        device,
        port_id,
        &status_trb_address))
    {
        kprintf(
            "[HUB GETS SUB s=%u p=%u]",
            hub_slot_id,
            port_id
        );

        return false;
    }

    if (!xhci_wait_transfer_event(
        hub_slot_id,
        1u,
        status_trb_address))
    {
        kprintf(
            "[HUB GETS WAIT s=%u p=%u]",
            hub_slot_id,
            port_id
        );

        return false;
    }

    if (device->descriptor_buffer.address == 0 ||
        device->descriptor_buffer.size < 4u)
    {
        return false;
    }

    buffer =
        (uint8_t *)device->descriptor_buffer.address;

    status =
        (uint16_t)buffer[0] |
        ((uint16_t)buffer[1] << 8);

    change =
        (uint16_t)buffer[2] |
        ((uint16_t)buffer[3] << 8);

    state->status = status;
    state->change = change;

    state->connected =
        (status & USB_HUB_PORT_CONNECTION) != 0;

    state->enabled =
        (status & USB_HUB_PORT_ENABLE) != 0;

    state->powered =
        (status & USB_HUB_PORT_POWER) != 0;

    state->resetting =
        (status & USB_HUB_PORT_RESET) != 0;

    /*
     * A disconnected port has no child speed to report.
     */
    if (!state->connected)
    {
        state->speed = XHCI_PORT_SPEED_UNKNOWN;
        return true;
    }

    /*
     * USB 2 hub port status:
     *   bit 9  = Low Speed
     *   bit 10 = High Speed
     * Neither bit set means Full Speed.
     */
    low_speed =
        (status & USB_HUB_PORT_LOW_SPEED) != 0;

    high_speed =
        (status & USB_HUB_PORT_HIGH_SPEED) != 0;

    /*
     * Both flags set is not a valid speed classification.
     * Do not guess a speed for an attached device.
     */
    if (low_speed && high_speed)
    {
        state->speed = XHCI_PORT_SPEED_UNKNOWN;
        return false;
    }

    if (low_speed)
    {
        state->speed = XHCI_PORT_SPEED_LOW;
    }
    else if (high_speed)
    {
        state->speed = XHCI_PORT_SPEED_HIGH;
    }
    else
    {
        state->speed = XHCI_PORT_SPEED_FULL;
    }

    return true;
}

bool xhci_hub_reset_port(
    uint8_t hub_slot_id,
    uint8_t port_id,
    const XHCI_HUB_PORT_STATE *initial_state
)
{
    XHCI_DEVICE *device;
    XHCI_HUB_PORT_STATE state;
    uint64_t status_trb_address;
    uint32_t i;
    uint32_t delay_ms;

    if (hub_slot_id == 0 ||
        hub_slot_id > xhci_controller.max_slots)
    {
        return false;
    }

    device =
    &xhci_controller.devices[hub_slot_id - 1u];

    if (!device->allocated ||
        !device->addressed ||
        !device->is_hub)
    {
        return false;
    }

    if (port_id == 0 ||
        port_id > device->hub_port_count)
    {
        return false;
    }

    if (initial_state == 0)
        return false;

    state = *initial_state;

    if (!state.connected)
        return false;

    if (!state.powered)
    {
        if (!xhci_submit_hid_control_request(
            device,
            USB_REQUEST_TYPE_HUB_SET_FEATURE,
            USB_REQUEST_SET_FEATURE,
            USB_HUB_FEATURE_PORT_POWER,
            port_id,
            &status_trb_address))
        {
            kprintf(
                "[HUB PWR SUB s=%u p=%u]",
                hub_slot_id, port_id
            );
            return false;
        }

        if (!xhci_wait_hid_control_request(
            device,
            status_trb_address))
        {
            kprintf(
                "[HUB PWR WAIT s=%u p=%u]",
                hub_slot_id, port_id
            );
            return false;
        }

        delay_ms =
        (uint32_t)device->hub_power_on_delay * 2u;

        for (i = 0; i < delay_ms; ++i)
            xhci_delay_1ms();
    }

    if (!xhci_submit_hid_control_request(
        device,
        USB_REQUEST_TYPE_HUB_SET_FEATURE,
        USB_REQUEST_SET_FEATURE,
        USB_HUB_FEATURE_PORT_RESET, //TODO SuperSpeed adds:  BH_PORT_RESET  selector 28. and  C_BH_PORT_RESET  selector 29.
        port_id,
        &status_trb_address))
    {
        return false;
    }

    if (!xhci_wait_hid_control_request(
        device,
        status_trb_address))
    {
        return false;
    }

    for (i = 0;
         i < XHCI_HUB_PORT_RESET_TIMEOUT;
    ++i)
         {
             if (!xhci_hub_get_port_state(
                 hub_slot_id,
                 port_id,
                 &state))
             {
                 return false;
             }

             if (!state.connected)
                 return false;

             if (!state.resetting && state.enabled)
                 break;

             xhci_delay_1ms();
         }

         if (i >= XHCI_HUB_PORT_RESET_TIMEOUT)
             return false;

    if (!xhci_submit_hid_control_request(
        device,
        USB_REQUEST_TYPE_HUB_CLEAR_FEATURE,
        USB_REQUEST_CLEAR_FEATURE,
        USB_HUB_FEATURE_C_PORT_RESET,
        port_id,
        &status_trb_address))
    {
        return false;
    }

    return xhci_wait_hid_control_request(
        device,
        status_trb_address
    );
}

static bool xhci_submit_get_hub_descriptor(
    XHCI_DEVICE *device,
    uint8_t descriptor_type,
    uint16_t length,
    uint64_t *status_trb_address
)
{
    uint8_t *setup;
    uint8_t *data;
    uint8_t *status;

    uint32_t setup_index;
    uint32_t data_index;
    uint32_t status_index;

    uint32_t setup_control;
    uint32_t data_control;
    uint32_t status_control;

    uint32_t td_size;

    uint64_t buffer_address;
    uint64_t boundary_end;

    if (device == 0)
        return false;

    if (status_trb_address == 0)
        return false;

    if (!device->allocated)
        return false;

    if (!device->addressed)
        return false;

    if (!device->is_hub)
        return false;

    if (device->slot_id == 0)
        return false;

    if (length == 0)
        return false;

    if (device->max_packet_size0 == 0)
        return false;

    if (device->descriptor_buffer.address == 0)
    {
        if (!dma_alloc(
            4096u,
            64u,
            &device->descriptor_buffer))
        {
            return false;
        }
    }

    if (device->descriptor_buffer.size < length)
        return false;

    xhci_zero(
        device->descriptor_buffer.address,
        device->descriptor_buffer.size
    );

    setup_index =
        device->ep0_ring_enqueue;

    if (setup_index >=
        XHCI_EP0_RING_TRBS - 1u)
        return false;

    if (!xhci_ep0_get_trb(
        device,
        setup_index,
        &setup))
        return false;

    *(uint32_t *)(setup + 0u) =
        0xA0u |
        (0x06u << 8) |
        ((uint32_t)descriptor_type << 24); // ✅

    *(uint32_t *)(setup + 4u) =
        ((uint32_t)length << 16);

    *(uint32_t *)(setup + 8u) =
        8u;

    setup_control =
        (XHCI_TRB_TYPE_SETUP_STAGE <<
        XHCI_TRB_TYPE_SHIFT) |
        (1u << 6) |
        (3u << 16) |
        device->ep0_ring_cycle;

    *(volatile uint32_t *)(setup + 12u) =
        setup_control;

    __asm__ volatile("" ::: "memory");

    xhci_ep0_ring_advance(device);

    data_index =
        device->ep0_ring_enqueue;

    if (!xhci_ep0_get_trb(
        device,
        data_index,
        &data))
        return false;

    buffer_address =
        (uint64_t)
        device->descriptor_buffer.physical;

    boundary_end =
        (buffer_address & ~0xFFFFull) +
        0x10000ull;

    if (buffer_address + length > boundary_end)
        return false;

    *(uint32_t *)(data + 0u) =
        (uint32_t)buffer_address;

    *(uint32_t *)(data + 4u) =
        (uint32_t)(buffer_address >> 32);

    *(uint32_t *)(data + 8u) =
        length;

    td_size =
        ((uint32_t)length +
        (uint32_t)device->max_packet_size0 - 1u) /
        (uint32_t)device->max_packet_size0;

    if (td_size != 0)
        --td_size;

    if (td_size > 31u)
        td_size = 31u;

    data_control =
        (XHCI_TRB_TYPE_DATA_STAGE <<
        XHCI_TRB_TYPE_SHIFT) |
        (td_size << 17) |
        (1u << 16) |
        (1u << 2) |
        device->ep0_ring_cycle;

    *(volatile uint32_t *)(data + 12u) =
        data_control;

    __asm__ volatile("" ::: "memory");

    xhci_ep0_ring_advance(device);

    status_index =
        device->ep0_ring_enqueue;

    if (!xhci_ep0_get_trb(
        device,
        status_index,
        &status))
        return false;

    *(uint32_t *)(status + 0u) = 0;
    *(uint32_t *)(status + 4u) = 0;
    *(uint32_t *)(status + 8u) = 0;

    status_control =
        (XHCI_TRB_TYPE_STATUS_STAGE <<
        XHCI_TRB_TYPE_SHIFT) |
        (1u << 5) |
        device->ep0_ring_cycle;

    *(volatile uint32_t *)(status + 12u) =
        status_control;

    __asm__ volatile("" ::: "memory");

    *status_trb_address =
        (uint64_t)
        device->ep0_ring.physical +
        ((uint64_t)status_index *
        XHCI_TRB_SIZE);

    xhci_ep0_ring_advance(device);

    __asm__ volatile("" ::: "memory");

    return xhci_ring_ep0_doorbell(
        device->slot_id
    );
}

bool xhci_configure_hub(
    uint8_t slot_id
)
{
    XHCI_DEVICE *device;
    uint8_t *buffer;
    uint64_t status_trb_address;
    uint8_t descriptor_type;
    uint8_t descriptor_length;
    uint8_t configuration_value;
    uint16_t configuration_length;
    uint16_t hub_descriptor_request_length;
    bool multi_tt;

    if (slot_id == 0 ||
        slot_id > xhci_controller.max_slots)
    {
        kprintf("[_cfg_hub Error 00!]");
        return false;
    }

    device =
        &xhci_controller.devices[slot_id - 1u];

    if (!device->allocated ||
        !device->addressed ||
        !device->is_hub)
    {
        kprintf("[_cfg_hub Error 01!]");
        return false;
    }

    if (device->descriptor_buffer.address == 0 ||
        device->descriptor_buffer.size < 9u)
    {
        kprintf("[_cfg_hub Error 02!]");
        return false;
    }

    configuration_length =
        (uint16_t)device->descriptor_buffer.size;

    if (!xhci_get_configuration_descriptor(
        slot_id,
        0,
        (uint8_t *)device->descriptor_buffer.address,
        configuration_length))
    {
        kprintf("[_cfg_hub Error 03!]");
        return false;
    }

    buffer =
        (uint8_t *)device->descriptor_buffer.address;

    if (buffer == 0)
    {
        kprintf("[_cfg_hub Error 04!]");
        return false;
    }

    configuration_length =
        xhci_usb_le16(buffer + 2u);

    if (configuration_length < 9u ||
        configuration_length > device->descriptor_buffer.size)
    {
        kprintf("[_cfg_hub Error 05!]");
        return false;
    }

    if (!xhci_parse_hub_configuration(
        buffer,
        configuration_length,
        &device->hub_configuration_info))
    {
        kprintf("[_cfg_hub Error 06!]");
        return false;
    }

    configuration_value =
        device->hub_configuration_info
            .descriptor.bConfigurationValue;

    if (configuration_value == 0)
    {
        kprintf("[_cfg_hub Error 07!]");
        return false;
    }

    device->hub_configuration_value =
        configuration_value;

    device->hub_interface_number =
        device->hub_configuration_info.interface_number;

    device->hub_port_count = 0;
    device->hub_characteristics = 0;
    device->hub_power_on_delay = 0;
    device->hub_tt_think_time = 0;
    device->hub_multi_tt = false;

    xhci_zero(
        device->child_slot_id,
        sizeof(device->child_slot_id)
    );

    /*
     * Determine the TT configuration from bDeviceProtocol.
     *
     * For a high-speed USB 2 hub:
     *   1 = Single-TT
     *   2 = Multi-TT
     */
    multi_tt =
    device->speed == XHCI_PORT_SPEED_HIGH &&
    device->device_protocol == 2u;

    if (device->speed == XHCI_PORT_SPEED_HIGH &&
        device->device_protocol != 1u &&
        device->device_protocol != 2u)
    {
        kprintf(
            "[HUB INVALID DEVICE PROTOCOL s=%u p=%u]\n",
            slot_id,
            device->device_protocol
        );

        return false;
    }

    device->hub_multi_tt = multi_tt;


    if (!xhci_allocate_hub_endpoint(device))
    {
        kprintf("[_cfg_hub Error 08!]");
        return false;
    }

    if (!xhci_submit_hid_control_request(
        device,
        0x00u,
        USB_REQUEST_SET_CONFIGURATION,
        configuration_value,
        0,
        &status_trb_address))
    {
        kprintf("[_cfg_hub Error 09!]");
        return false;
    }

    if (!xhci_wait_hid_control_request(
        device,
        status_trb_address))
    {
        kprintf("[_cfg_hub Error 0A!]");
        return false;
    }

    device->configuration_value =
        configuration_value;

    /*
     * Preserve the current hub-descriptor selection.
     * SuperSpeed downstream port enumeration is explicitly
     * rejected by xhci_hub_get_port_state() below.
     */
    if (device->speed == XHCI_PORT_SPEED_SUPER ||
        device->speed == XHCI_PORT_SPEED_SUPER_PLUS)
    {
        descriptor_type = 0x2Au;
        hub_descriptor_request_length = 12u;
    }
    else
    {
        descriptor_type = USB_DESCRIPTOR_TYPE_HUB;
        hub_descriptor_request_length = 64u;
    }

    if (!xhci_submit_get_hub_descriptor(
        device,
        descriptor_type,
        hub_descriptor_request_length,
        &status_trb_address))
    {
        kprintf("[_cfg_hub Error 0B!]");
        return false;
    }

    if (!xhci_wait_transfer_event(
        slot_id,
        1u,
        status_trb_address))
    {
        kprintf("[_cfg_hub Error 0C!]");
        return false;
    }

    buffer =
        (uint8_t *)device->descriptor_buffer.address;

    if (buffer == 0)
    {
        kprintf("[_cfg_hub Error 0D!]");
        return false;
    }

    descriptor_length = buffer[0];

    if (descriptor_length < 3u ||
        buffer[1] != descriptor_type)
    {
        kprintf("[_cfg_hub Error 0E!]");
        return false;
    }

    if (descriptor_length > device->descriptor_buffer.size)
    {
        kprintf("[_cfg_hub Error 0F!]");
        return false;
    }

    /*
     * Validate the minimum descriptor lengths before reading
     * fields specific to each hub descriptor type.
     */
    if (descriptor_type == 0x2Au &&
        descriptor_length < 12u)
    {
        kprintf("[_cfg_hub Invalid SS descriptor!]");
        return false;
    }

    if (descriptor_type == USB_DESCRIPTOR_TYPE_HUB &&
        descriptor_length < 7u)
    {
        kprintf("[_cfg_hub Invalid USB2 descriptor!]");
        return false;
    }

    device->hub_port_count = buffer[2];

    if (device->hub_port_count == 0)
    {
        kprintf("[_cfg_hub Error 10!]");
        return false;
    }

    device->hub_endpoint.change_bitmap_length =
        (uint16_t)(
            ((uint32_t)device->hub_port_count + 1u + 7u) / 8u
        );

    if (device->hub_endpoint.change_bitmap_length == 0 ||
        device->hub_endpoint.change_bitmap_length >
            device->hub_endpoint.status_buffer.size)
    {
        kprintf("[_cfg_hub Error 10+!]");
        return false;
    }

    /*
     * These fields are part of the USB 2 hub descriptor.
     * Do not interpret bytes at these offsets in a USB 3
     * hub descriptor as USB 2 characteristics.
     */
    if (descriptor_type == USB_DESCRIPTOR_TYPE_HUB)
    {
        device->hub_characteristics =
            xhci_usb_le16(buffer + 3u);

        device->hub_power_on_delay =
            buffer[5];

        device->hub_tt_think_time =
            (uint8_t)(
                (device->hub_characteristics &
                 USB_HUB_TTTT_MASK) >>
                USB_HUB_TTTT_SHIFT
            );
    }

    if (device->hub_configuration_info.alternate_setting != 0u)
    {
        if (!xhci_submit_set_interface(
            device,
            device->hub_configuration_info.interface_number,
            device->hub_configuration_info.alternate_setting))
        {
            kprintf("[_cfg_hub Error 11!]");
            return false;
        }
    }

    if (!xhci_configure_hub_context(device))
    {
        kprintf("[_cfg_hub Error 12!]");
        return false;
    }

    device->hub_endpoint.configured = true;
    device->configured = true;

    return true;
}

// HACK
bool xhci_address_device_timed_out(void)
{
    return xhci_controller.address_timeout;
}

bool xhci_transfer_timed_out(void)
{
    return xhci_controller.transfer_timeout;
}

// TODO public bitmap API
// bool xhci_hub_take_change_bitmap(   // NOTE: called in usb_process_hub_changes() in USB.c
//     uint8_t hub_slot_id,
//     uint8_t *bitmap,
//     uint16_t bitmap_length
// )
// {
//     XHCI_DEVICE *device;
//     XHCI_HUB_ENDPOINT *endpoint;
//     uint16_t length;
//     uint16_t i;
//     uint8_t *source;
//
//     if (bitmap == 0)
//     {
//         static bool logged = false;
//         if (!logged)
//         {
//             kprintf("_bitmap Error 0!");
//             logged = true;
//         }
//         return false;
//     }
//
//     if (hub_slot_id == 0 ||
//         hub_slot_id > xhci_controller.max_slots)
//     {
//         static bool logged = false;
//         if (!logged)
//         {
//             kprintf("_bitmap Error 1!");
//             logged = true;
//         }
//         return false;
//     }
//
//     device =
//         &xhci_controller.devices[
//             hub_slot_id - 1u
//         ];
//
//     if (!device->allocated ||
//         !device->is_hub ||
//         !device->configured)
//     {
//         static bool logged = false;
//         if (!logged)
//         {
//             kprintf("_bitmap Error 2!");
//             logged = true;
//         }
//         return false;
//     }
//
//     endpoint = &device->hub_endpoint;
//
//     // Why are we relying on the interrupt bitmap to discover devices that are already physically attached, when we already have a complete synchronous hub-port enumeration path?
//     //if (!endpoint->present) //TEST, got _bitmap Error 4!
//     if (!endpoint->present || !endpoint->change_pending)
//     {
//         static bool logged = false;
//         if (!logged)
//         {
//             kprintf("_bitmap Error 3!");
//             logged = true;
//         }
//         return false;
//     }
//
//     length = endpoint->status_length;
//
//     if (length == 0 ||
//         length > bitmap_length)
//     {
//         static bool logged = false;
//         if (!logged)
//         {
//             kprintf("_bitmap Error 4!");
//             logged = true;
//         }
//         return false;
//     }
//
//     source = (uint8_t *)endpoint->status_buffer.address;
//
//     if (source == 0)
//     {
//         static bool logged = false;
//         if (!logged)
//         {
//             kprintf("_bitmap Error 5!");
//             logged = true;
//         }
//         return false;
//     }
//
//     for (i = 0; i < length; ++i)
//     {
//         bitmap[i] = source[i];
//     }
//
//     for (; i < bitmap_length; ++i)
//         bitmap[i] = 0;
//
//     endpoint->status_length = 0;
//     endpoint->change_pending = false;
//
//     return true;
// }

//HACK to power Hubs
bool xhci_hub_power_port(
    uint8_t hub_slot_id,
    uint8_t port_id
)
{
    XHCI_DEVICE *device;
    uint64_t status_trb_address;
    uint16_t power_mode;
    uint32_t delay_ms;
    uint32_t i;

    if (hub_slot_id == 0 ||
        hub_slot_id > xhci_controller.max_slots)
    {
        return false;
    }

    device = &xhci_controller.devices[hub_slot_id - 1u];

    if (!device->allocated ||
        !device->addressed ||
        !device->is_hub)
    {
        return false;
    }

    if (port_id == 0 ||
        port_id > device->hub_port_count)
    {
        return false;
    }

    /*
     * This implementation supports USB 2 hubs only.
     * Do not interpret USB 3 hub characteristics as USB 2.
     */

    // BUG ! TODO fix; we need USB 3 hub support!
    if (device->speed != XHCI_PORT_SPEED_FULL &&
        device->speed != XHCI_PORT_SPEED_HIGH)
    {
        return false;
    }

    power_mode = device->hub_characteristics & 0x0003u;

    /*
     * 2 = no power switching: the hub controls its port power.
     * No PORT_POWER request is required.
     */
    if (power_mode == 2u)
        return true;

    /*
     * Power the downstream port before asking for its status.
     */
    if (!xhci_submit_hid_control_request(
        device,
        USB_REQUEST_TYPE_HUB_SET_FEATURE,
        USB_REQUEST_SET_FEATURE,
        USB_HUB_FEATURE_PORT_POWER,
        port_id,
        &status_trb_address))
    {
        kprintf("[HUB POWER SUB s=%u p=%u]\n",
                hub_slot_id, port_id);
        return false;
    }

    if (!xhci_wait_hid_control_request(
        device,
        status_trb_address))
    {
        kprintf("[HUB POWER WAIT s=%u p=%u]\n",
                hub_slot_id, port_id);
        return false;
    }

    /*
     * bPwrOn2PwrGood is measured in 2 ms units.
     */
    delay_ms = (uint32_t)device->hub_power_on_delay * 2u;

    for (i = 0; i < delay_ms; ++i)
        xhci_delay_1ms();

    return true;
}

// controller states
bool xhci_select_controller(uint32_t index)
{
    if (index >= USB_MAX_XHCI_CONTROLLERS)
        return false;

    xhci_active_controller = index;
    return true;
}

uint32_t xhci_get_active_controller(void)
{
    return xhci_active_controller;
}

//BEGIN USB Stick FAS
//Helper functions
static bool xhci_initialize_bulk_transfer_ring(
    XHCI_BULK_ENDPOINT *endpoint
)
{
    uint8_t *ring;
    uint32_t link_offset;
    uint32_t *control;

    if (endpoint == 0)
        return false;

    if (endpoint->transfer_ring.address == 0)
        return false;

    if (endpoint->transfer_ring.physical == 0)
        return false;

    if (endpoint->transfer_ring.size < XHCI_BULK_TRANSFER_RING_TRBS * XHCI_TRB_SIZE)
    {
        return false;
    }

    ring = (uint8_t *)endpoint->transfer_ring.address;

    xhci_zero(
        ring,
        endpoint->transfer_ring.size
    );

    link_offset = (XHCI_BULK_TRANSFER_RING_TRBS - 1u) * XHCI_TRB_SIZE;

    *(uint32_t *)(ring + link_offset + 0u) = (uint32_t)endpoint->transfer_ring.physical;

    *(uint32_t *)(ring + link_offset + 4u) = (uint32_t)((uint64_t)endpoint->transfer_ring.physical >> 32);

    *(uint32_t *)(ring + link_offset + 8u) = 0;

    control = (uint32_t *)(ring + link_offset + 12u);

    *control =
        (XHCI_TRB_TYPE_LINK << XHCI_TRB_TYPE_SHIFT) |
        XHCI_TRB_LINK_TC |
        XHCI_TRB_CYCLE;

    endpoint->transfer_ring_enqueue = 0;
    endpoint->transfer_ring_cycle = 1u;
    endpoint->transfer_pending = false;
    endpoint->pending_trb_physical = 0;
    endpoint->pending_length = 0;
    endpoint->actual_length = 0;
    endpoint->completion_code = 0;

    return true;
}

static void xhci_bulk_transfer_ring_advance(XHCI_BULK_ENDPOINT *endpoint)
{
    uint8_t *ring;
    uint32_t link_offset;
    uint32_t *control;

    if (endpoint == 0)
        return;

    if (endpoint->transfer_ring.address == 0)
        return;

    if (endpoint->transfer_ring_enqueue >= XHCI_BULK_TRANSFER_RING_TRBS - 2u)
    {
        ring = (uint8_t *)endpoint->transfer_ring.address;

        link_offset = (XHCI_BULK_TRANSFER_RING_TRBS - 1u) * XHCI_TRB_SIZE;

        control = (uint32_t *)(ring + link_offset + 12u);

        *control = (*control & ~XHCI_TRB_CYCLE) | (endpoint->transfer_ring_cycle & XHCI_TRB_CYCLE);

        endpoint->transfer_ring_cycle ^= 1u;
        endpoint->transfer_ring_enqueue = 0;
    }
    else
    {
        ++endpoint->transfer_ring_enqueue;
    }
}

bool xhci_configure_bulk_endpoint(
    uint32_t controller_index,
    uint8_t slot_id,
    uint8_t endpoint_address,
    uint16_t max_packet_size
)
{
    XHCI_DEVICE *device;
    XHCI_BULK_ENDPOINT *endpoint;
    XHCI_BULK_ENDPOINT *other_bulk;

    uint8_t *input;
    uint32_t *control;
    uint32_t *slot;
    uint32_t *endpoint_context;

    uint32_t context_entries;
    uint32_t endpoint_id;
    uint32_t endpoint_type;
    uint32_t i;
    uint32_t ring_size;
    uint32_t context_count;

    uint64_t dequeue;
    uint64_t command_trb_address;

    uint32_t previous_controller;
    bool result;

    previous_controller = xhci_get_active_controller();

    if (!xhci_select_controller(controller_index))
        return false;

    result = false;
    command_trb_address = 0;

    if (!xhci_controller.running)
        goto done;

    if (slot_id == 0 || slot_id > xhci_controller.max_slots)
    {
        goto done;
    }

    if ((endpoint_address & 0x0Fu) == 0)
        goto done;

    if (max_packet_size == 0)
        goto done;

    device = xhci_get_device(slot_id);

    if (device == NULL)
        goto done;

    if (!device->allocated || !device->addressed)
        goto done;

    if (device->slot_id != slot_id)
        goto done;

    endpoint_id = XHCI_EP_ID_FROM_ADDRESS(endpoint_address);

    if (endpoint_id == 0 || endpoint_id > XHCI_MAX_ENDPOINT_ID)
    {
        goto done;
    }

    if ((endpoint_address & 0x80u) != 0)
    {
        endpoint = &device->bulk_in;
        other_bulk = &device->bulk_out;

        endpoint_type = XHCI_EP_CONTEXT_TYPE_BULK_IN;
    }
    else
    {
        endpoint = &device->bulk_out;
        other_bulk = &device->bulk_in;

        endpoint_type = XHCI_EP_CONTEXT_TYPE_BULK_OUT;
    }

    if (endpoint->present)
    {
        if (endpoint->endpoint_address != endpoint_address || endpoint->endpoint_id != endpoint_id || endpoint->max_packet_size != max_packet_size)
        {
            goto done;
        }

        if (endpoint->halted || endpoint->transfer_pending)
        {
            goto done;
        }

        if (endpoint->configured)
        {
            result = true;
            goto done;
        }
    }
    else
    {
        xhci_zero(endpoint, sizeof(*endpoint));

        endpoint->present = true;
        endpoint->endpoint_address = endpoint_address;
        endpoint->endpoint_id = (uint8_t)endpoint_id;
        endpoint->max_packet_size = max_packet_size;
    }

    if (device->input_context.address == 0 || device->input_context.physical == 0)
    {
        goto done;
    }

    if (xhci_controller.context_size == 0)
        goto done;


    context_count = XHCI_INPUT_CONTEXT_CONTEXTS;

    if (context_count <= endpoint_id + 1u)
        goto done;


    ring_size = XHCI_BULK_TRANSFER_RING_TRBS * XHCI_TRB_SIZE;

    if (endpoint->transfer_ring.address == 0)
    {
        if (endpoint->transfer_ring.physical != 0)
            goto done;

        if (!dma_alloc(
                ring_size,
                64u,
                &endpoint->transfer_ring))
        {
            goto done;
        }

        if (endpoint->transfer_ring.address == 0 || endpoint->transfer_ring.physical == 0 || endpoint->transfer_ring.size < ring_size)
        {
            goto done;
        }

        if (!xhci_initialize_bulk_transfer_ring(endpoint))
            goto done;
    }
    else
    {
        if (endpoint->transfer_ring.physical == 0 || endpoint->transfer_ring.size < ring_size)
        {
            goto done;
        }
    }

    input = (uint8_t *)device->input_context.address;

    xhci_zero_context_array(
        input,
        XHCI_INPUT_CONTEXT_CONTEXTS
    );

    control = (uint32_t *)input;

    slot = (uint32_t *)(input + xhci_controller.context_size);

    control[0] = 0;

    control[1] = XHCI_INPUT_CONTROL_ADD_SLOT | (1u << endpoint_id);

    slot[0] = device->route_string & XHCI_SLOT_CONTEXT_ROUTE_STRING_MASK;
    slot[0] |= ((uint32_t)device->speed << XHCI_SLOT_CONTEXT_SPEED_SHIFT) & XHCI_SLOT_CONTEXT_SPEED_MASK;

    if (device->is_hub)
    {
        slot[0] |= XHCI_SLOT_CONTEXT_HUB;

        if (device->hub_multi_tt)
            slot[0] |= XHCI_SLOT_CONTEXT_MTT;
    }

    context_entries = endpoint_id;


    for (i = 0; i < device->hid_interface_count && i < XHCI_MAX_HID_INTERFACES; ++i)
    {
        if (device->hid_endpoints[i].present && device->hid_endpoints[i].configured && device->hid_endpoints[i].endpoint_id > context_entries)
        {
            context_entries = device->hid_endpoints[i].endpoint_id;
        }
    }

    if (device->hub_endpoint.present && device->hub_endpoint.configured && device->hub_endpoint.endpoint_id > context_entries)
    {
        context_entries = device->hub_endpoint.endpoint_id;
    }

    if (other_bulk->present && other_bulk->configured && other_bulk->endpoint_id > context_entries)
    {
        context_entries = other_bulk->endpoint_id;
    }

    slot[0] |= (context_entries << XHCI_SLOT_CONTEXT_CONTEXT_ENTRIES_SHIFT) & XHCI_SLOT_CONTEXT_CONTEXT_ENTRIES_MASK;

    slot[1] = ((uint32_t)device->root_port_id << XHCI_SLOT_CONTEXT_ROOT_HUB_PORT_SHIFT) & XHCI_SLOT_CONTEXT_ROOT_HUB_PORT_MASK;

    xhci_fill_slot_topology_context(device, slot);

    endpoint_context = (uint32_t *)(input + ((endpoint_id + 1u) * xhci_controller.context_size));

    endpoint_context[0] = 0;

    endpoint_context[1] =
        (3u << XHCI_EP_CONTEXT_CERR_SHIFT) |
        (endpoint_type <<
         XHCI_EP_CONTEXT_TYPE_SHIFT) |
        ((uint32_t)max_packet_size <<
         XHCI_EP_CONTEXT_MAX_PACKET_SHIFT);

    if ((endpoint->transfer_ring.physical & 0x0Fu) != 0)
        goto done;

    dequeue = (uint64_t)endpoint->transfer_ring.physical;

    dequeue |= XHCI_EP_CONTEXT_DEQUEUE_DCS;

    endpoint_context[2] = (uint32_t)dequeue;
    endpoint_context[3] = (uint32_t)(dequeue >> 32);

    endpoint_context[4] = 0x1000u;

    if (!xhci_submit_configure_endpoint_command(device, &command_trb_address))
    {
        goto done;
    }

    if (!xhci_wait_configure_endpoint(device, command_trb_address))
    {
        goto done;
    }

    endpoint->configured = true;
    endpoint->halted = false;
    endpoint->transfer_pending = false;

    result = true;

done:

    xhci_select_controller(previous_controller);
    return result;
}

bool xhci_bulk_transfer(
    uint32_t controller_index,
    uint8_t slot_id,
    uint8_t endpoint_address,
    void *buffer,
    uint32_t length,
    uint32_t *actual_length,
    uint32_t timeout_ms
)
{
    XHCI_DEVICE *device;
    XHCI_BULK_ENDPOINT *endpoint;
    XHCI_EVENT event;
    XHCI_EVENT_MATCH match;
    uint8_t *ring;
    uint32_t endpoint_id;
    uint32_t index;
    uint32_t offset;
    uint32_t control;
    uint32_t doorbell_offset;
    uint32_t residual;
    uint32_t i;
    uint32_t wait_limit;
    uint64_t buffer_physical;
    uint64_t trb_physical;
    uint32_t previous_controller;
    bool result;

    endpoint = 0;
    endpoint_id = 0;
    trb_physical = 0;
    buffer_physical = 0;
    doorbell_offset = 0;
    result = false;

    if (actual_length != 0)
        *actual_length = 0;

    if (actual_length == 0 || buffer == 0 || length == 0 || length > XHCI_BULK_MAX_TRB_LENGTH)
    {
        kprintf(
            "xHCI BULK REJECT: invalid arguments buffer=%p len=%u actual=%p\n",
            buffer,
            (unsigned int)length,
            (void *)actual_length
        );
        return false;
    }

    previous_controller = xhci_get_active_controller();

    if (!xhci_select_controller(controller_index))
    {
        kprintf(
            "xHCI BULK REJECT: controller selection failed controller=%u\n",
            (unsigned int)controller_index
        );
        return false;
    }

    xhci_controller.transfer_timeout = false;

    if (!xhci_controller.running)
    {
        kprintf(
            "xHCI BULK REJECT: controller not running controller=%u\n",
            (unsigned int)controller_index
        );
        goto done;
    }

    if (slot_id == 0 ||
        slot_id > xhci_controller.max_slots)
    {
        kprintf(
            "xHCI BULK REJECT: invalid slot=%u max_slots=%u\n",
            (unsigned int)slot_id,
            (unsigned int)xhci_controller.max_slots
        );
        goto done;
    }

    if ((endpoint_address & 0x0Fu) == 0)
    {
        kprintf(
            "xHCI BULK REJECT: endpoint zero slot=%u addr=%02x\n",
            (unsigned int)slot_id,
            (unsigned int)endpoint_address
        );
        goto done;
    }

    device = xhci_get_device(slot_id);

    if (device == 0)
    {
        kprintf(
            "xHCI BULK REJECT: device missing slot=%u\n",
            (unsigned int)slot_id
        );
        goto done;
    }

    if (!device->allocated || !device->addressed)
    {
        kprintf(
            "xHCI BULK REJECT: device state slot=%u allocated=%u addressed=%u\n",
            (unsigned int)slot_id,
            (unsigned int)device->allocated,
            (unsigned int)device->addressed
        );
        goto done;
    }

    endpoint_id = XHCI_EP_ID_FROM_ADDRESS(endpoint_address);

    if (endpoint_id == 0 || endpoint_id > XHCI_MAX_ENDPOINT_ID)
    {
        kprintf(
            "xHCI BULK REJECT: invalid endpoint ID slot=%u addr=%02x ep=%u\n",
            (unsigned int)slot_id,
            (unsigned int)endpoint_address,
            (unsigned int)endpoint_id
        );
        goto done;
    }

    if ((endpoint_address & 0x80u) != 0)
        endpoint = &device->bulk_in;
    else
        endpoint = &device->bulk_out;

    if (!endpoint->present)
    {
        kprintf(
            "xHCI BULK REJECT: endpoint absent slot=%u ep=%u addr=%02x\n",
            (unsigned int)slot_id,
            (unsigned int)endpoint_id,
            (unsigned int)endpoint_address
        );
        goto done;
    }

    if (!endpoint->configured)
    {
        kprintf(
            "xHCI BULK REJECT: endpoint not configured slot=%u ep=%u addr=%02x\n",
            (unsigned int)slot_id,
            (unsigned int)endpoint_id,
            (unsigned int)endpoint_address
        );
        goto done;
    }

    if (endpoint->halted)
    {
        kprintf("xHCI BULK REJECT: Genesis SRAM unavailable\n");
        goto done;
    }

    if (endpoint->transfer_pending)
    {
        kprintf(
            "xHCI BULK REJECT: transfer pending slot=%u ep=%u addr=%02x trb=%08x:%08x len=%u\n",
            (unsigned int)slot_id,
            (unsigned int)endpoint_id,
            (unsigned int)endpoint_address,
            (unsigned int)(endpoint->pending_trb_physical >> 32),
            (unsigned int)endpoint->pending_trb_physical,
            (unsigned int)endpoint->pending_length
        );
        goto done;
    }

    if (endpoint->endpoint_address != endpoint_address || endpoint->endpoint_id != endpoint_id)
    {
        kprintf(
            "xHCI BULK REJECT: endpoint mismatch slot=%u requested_addr=%02x requested_ep=%u configured_addr=%02x configured_ep=%u\n",
            (unsigned int)slot_id,
            (unsigned int)endpoint_address,
            (unsigned int)endpoint_id,
            (unsigned int)endpoint->endpoint_address,
            (unsigned int)endpoint->endpoint_id
        );
        goto done;
    }

    if (endpoint->transfer_ring.address == 0 || endpoint->transfer_ring.physical == 0)
    {
        kprintf(
            "xHCI BULK REJECT: invalid transfer ring slot=%u ep=%u cpu=%p phys=%08x\n",
            (unsigned int)slot_id,
                (unsigned int)endpoint_id,
                endpoint->transfer_ring.address,
                (unsigned int)endpoint->transfer_ring.physical
        );
        goto done;
    }

    if (endpoint->transfer_ring_enqueue >= XHCI_BULK_TRANSFER_RING_TRBS - 1u)
    {
        kprintf(
            "xHCI BULK REJECT: ring enqueue out of range slot=%u ep=%u enqueue=%u cycle=%u\n",
            (unsigned int)slot_id,
            (unsigned int)endpoint_id,
            (unsigned int)endpoint->transfer_ring_enqueue,
            (unsigned int)endpoint->transfer_ring_cycle
        );
        goto done;
    }

    //NOTE: DMA pool is identity-mapped: CPU and physical addresses match. Valid only for buffers residing in the DMA pool.
    buffer_physical = (uint64_t)(uintptr_t)buffer;

    if (buffer_physical == 0 || buffer_physical > 0xFFFFFFFFull)
    {
        kprintf(
            "xHCI BULK REJECT: invalid DMA address slot=%u ep=%u buffer=%p dma=%08x:%08x len=%u\n",
            (unsigned int)slot_id,
            (unsigned int)endpoint_id,
            buffer,
            (unsigned int)(buffer_physical >> 32),
            (unsigned int)buffer_physical,
            (unsigned int)length
        );
        goto done;
    }

    doorbell_offset = xhci_controller.dboff + ((uint32_t)slot_id * 4u);

    if (!xhci_range_valid(
        doorbell_offset,
        sizeof(uint32_t)))
    {
        kprintf(
            "xHCI BULK REJECT: invalid doorbell offset=%08x slot=%u\n",
            (unsigned int)doorbell_offset,
            (unsigned int)slot_id
        );
        goto done;
    }

    ring = (uint8_t *)endpoint->transfer_ring.address;
    index = endpoint->transfer_ring_enqueue;
    offset = index * XHCI_TRB_SIZE;

    trb_physical = (uint64_t)endpoint->transfer_ring.physical + ((uint64_t)index * XHCI_TRB_SIZE);

    *(uint32_t *)(ring + offset + 0u) = (uint32_t)buffer_physical;
    *(uint32_t *)(ring + offset + 4u) = (uint32_t)(buffer_physical >> 32);
    *(uint32_t *)(ring + offset + 8u) = length;

    control = (XHCI_TRB_TYPE_NORMAL << XHCI_TRB_TYPE_SHIFT) | XHCI_TRB_NORMAL_IOC | XHCI_TRB_NORMAL_ISP;

    *(uint32_t *)(ring + offset + 12u) = control;

    __asm__ volatile("" ::: "memory");

    *(volatile uint32_t *)(ring + offset + 12u) = control | (endpoint->transfer_ring_cycle & XHCI_TRB_CYCLE);

    endpoint->transfer_pending = true;
    endpoint->pending_trb_physical = trb_physical;
    endpoint->pending_length = length;
    endpoint->actual_length = 0;
    endpoint->completion_code = 0;

    __asm__ volatile("" ::: "memory");

    xhci_bulk_transfer_ring_advance(endpoint);

    *(volatile uint32_t *)(xhci_controller.mmio + doorbell_offset) = endpoint_id;

    match.type = XHCI_TRB_TYPE_TRANSFER_EVENT;
    match.slot_id = slot_id;
    match.endpoint_id = (uint8_t)endpoint_id;
    match.parameter = trb_physical;

    match.match_type = true;
    match.match_slot_id = true;
    match.match_endpoint_id = true;
    match.match_parameter = true;

    wait_limit = timeout_ms;

    if (wait_limit == 0)
        wait_limit = XHCI_TIMEOUT;  // ⚠️ tested 256u; seems to work too? TODO: expensive synchronous waiting mechanism. One READ(10) = CBW + DATA IN + CSW. But the delay only occurs when the completion event isn't available.

    for (i = 0; i < wait_limit; ++i)
    {
        xhci_drain_events();

        if (!xhci_event_queue_take_matching(&match, &event))
        {
            xhci_delay_1ms();
            continue;
        }

        endpoint->completion_code = event.completion_code;
        residual = event.transfer_length;

        if (residual > length)
        {
            kprintf(
                "xHCI BULK ERR: invalid residual slot=%u ep=%u addr=%02x cc=%u residual=%u len=%u trb=%08x:%08x\n",
                (unsigned int)slot_id,
                (unsigned int)endpoint_id,
                (unsigned int)endpoint_address,
                (unsigned int)event.completion_code,
                (unsigned int)residual,
                (unsigned int)length,
                (unsigned int)(trb_physical >> 32),
                (unsigned int)trb_physical
            );

            endpoint->halted = true;
            endpoint->transfer_pending = false;
            goto done;
        }

        endpoint->actual_length = length - residual;
        *actual_length = endpoint->actual_length;
        endpoint->transfer_pending = false;

        if (event.completion_code != XHCI_COMPLETION_SUCCESS && event.completion_code != XHCI_COMPLETION_SHORT_PACKET)
        {
            kprintf("xHCI BULK ERROR: USB Stick unplugged?\n");
        }

        if (event.completion_code == XHCI_COMPLETION_SUCCESS || event.completion_code == XHCI_COMPLETION_SHORT_PACKET)
        {
            result = true;
            goto done;
        }

        endpoint->halted = true;
        *actual_length = 0;
        endpoint->actual_length = 0;
        goto done;
    }

    xhci_controller.transfer_timeout = true;
    endpoint->halted = true;

    kprintf(
        "xHCI BULK TIMEOUT: slot=%u ep=%u addr=%02x len=%u trb=%08x:%08x enqueue=%u cycle=%u\n",
        (unsigned int)slot_id,
        (unsigned int)endpoint_id,
        (unsigned int)endpoint_address,
        (unsigned int)length,
        (unsigned int)(trb_physical >> 32),
        (unsigned int)trb_physical,
        (unsigned int)endpoint->transfer_ring_enqueue,
        (unsigned int)endpoint->transfer_ring_cycle
    );

done:
    (void)xhci_select_controller(previous_controller);
    return result;
}

//END USB Stick FAS
