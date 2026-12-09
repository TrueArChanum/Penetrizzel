
// PCI.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "PCI.h"
#include "cpu.h"
#include "kprintf.h"

// PCI configuration mechanism #1
#define PCI_CONFIG_ADDRESS 0xCF8
#define PCI_CONFIG_DATA 0xCFC

// Standard PCI configuration-space offsets
#define PCI_VENDOR_ID 0x00
#define PCI_DEVICE_ID 0x02
#define PCI_COMMAND 0x04
#define PCI_STATUS 0x06
#define PCI_REVISION_ID 0x08
#define PCI_PROG_IF 0x09
#define PCI_SUBCLASS 0x0A
#define PCI_CLASS_CODE 0x0B
#define PCI_CACHE_LINE_SIZE 0x0C
#define PCI_LATENCY_TIMER 0x0D
#define PCI_HEADER_TYPE 0x0E
#define PCI_BIST 0x0F

#define PCI_BAR0 0x10
#define PCI_BAR1 0x14
#define PCI_BAR2 0x18
#define PCI_BAR3 0x1C
#define PCI_BAR4 0x20
#define PCI_BAR5 0x24

#define PCI_INTERRUPT_LINE 0x3C
#define PCI_INTERRUPT_PIN 0x3D

// PCI constants
#define PCI_INVALID_VENDOR_ID 0xFFFF
#define PCI_SECONDARY_BUS 0x19
#define PCI_SUBORDINATE_BUS 0x1A

#define PCI_SUBCLASS_PCI_TO_PCI_BRIDGE 0x04

// Header types
#define PCI_HEADER_TYPE_NORMAL 0x00
#define PCI_HEADER_TYPE_BRIDGE 0x01
#define PCI_HEADER_TYPE_CARDBUS 0x02 // TODO use it! and explicitly don't treat it as a six-BAR normal device.

// PCI class codes
#define PCI_CLASS_UNCLASSIFIED 0x00
#define PCI_CLASS_MASS_STORAGE 0x01
#define PCI_CLASS_NETWORK 0x02
#define PCI_CLASS_DISPLAY 0x03
#define PCI_CLASS_MULTIMEDIA 0x04
#define PCI_CLASS_MEMORY 0x05
#define PCI_CLASS_BRIDGE 0x06
#define PCI_CLASS_SIMPLE_COMM 0x07
#define PCI_CLASS_BASE_SYSTEM 0x08
#define PCI_CLASS_INPUT 0x09
#define PCI_CLASS_DOCKING 0x0A
#define PCI_CLASS_PROCESSOR 0x0B

#define PCI_CLASS_WIRELESS 0x0D
#define PCI_CLASS_INTELLIGENT_IO 0x0E
#define PCI_CLASS_SATELLITE 0x0F
#define PCI_CLASS_CRYPTO 0x10
#define PCI_CLASS_SIGNAL_PROCESSING 0x11

// USB
#define PCI_PROGIF_UHCI 0x00
#define PCI_PROGIF_OHCI 0x10
#define PCI_PROGIF_EHCI 0x20
#define PCI_PROGIF_XHCI 0x30

// PCI stuff
#define PCI_MAX_DEVICES 128u       // a PCI device can expose up to 8 PCI functions.  NOTE: my PC has Hex:28 -> 40x "functions."

typedef struct
{
    bool visited;
    bool reachable;
} PCI_BUS_STATE;

static PCI_BUS_STATE pci_bus_state[PCI_MAX_BUSES];

static PCI_DEVICE devices[PCI_MAX_DEVICES];
#define pci_devices devices

// //BEGIN GUARD
// #define PCI_GUARD_LOW  0xDEADBABEu
// #define PCI_GUARD_HIGH 0xCAFEBABEu
//
// static struct
// {
//     uint32_t guard_low;
//     PCI_DEVICE devices[PCI_MAX_DEVICES];
//     uint32_t guard_high;
// } pci_device_storage;
//
// #define pci_devices (pci_device_storage.devices)
//
// typedef struct
// {
//     bool visited;
//     bool reachable;
// } PCI_BUS_STATE;
//
// static PCI_BUS_STATE pci_bus_state[PCI_MAX_BUSES];
//
// bool pci_check_guards(void)
// {
//     if (pci_device_storage.guard_low != PCI_GUARD_LOW ||
//         pci_device_storage.guard_high != PCI_GUARD_HIGH)
//     {
//         kprintf("PCI: DEVICE ARRAY GUARD CORRUPTED!\n");
//         kprintf("PCI: low  = 0x%08X\n",
//                 pci_device_storage.guard_low);
//         kprintf("PCI: high = 0x%08X\n",
//                 pci_device_storage.guard_high);
//         return false;
//     }
//
//     return true;
// }
// //END GUARD


static uint32_t pci_device_count;

// internal interrupt state
static PCI_INTERRUPT_MODE pci_interrupt_modes[PCI_MAX_DEVICES];

#define PCI_ENABLE_BAR_PROBING      1
#define PCI_ENABLE_BUS_ASSIGNMENT   1
#define PCI_SCAN_MODE_TOPOLOGY      1
#define PCI_SCAN_MODE_ALL_BUSES     1       // TODO set to 2  ?

// #define PCI_ENABLE_RAW_SCAN         1

#define PCI_SCAN_MODE PCI_SCAN_MODE_TOPOLOGY

// DE-BUG only
// #define PCI_RAW_SCAN_MAX_DEVICES 512
// static PCI_RAW_DEVICE pci_raw_devices[PCI_RAW_SCAN_MAX_DEVICES];
// static uint32_t pci_raw_device_count;
// DE-BUG only

// NOTE: PCI enumeration is running with maskable interrupts disabled.




/*
 ===========================================================================
 BAR bit definitions
 ============================================================================
 I/O BAR:
 bit 0 = 1

 bits 31:2 = base address

 Memory BAR:
 bit 0     = 0

 bits 2:1  = memory BAR type

 bit 3     = prefetchable

 bits 31:4 = base address
 */

#define PCI_BAR_IO_BIT          0x00000001u
#define PCI_BAR_MEM_TYPE_MASK   0x00000006u
#define PCI_BAR_MEM_PREFETCH    0x00000008u

#define PCI_BAR_MEM_TYPE_32     0x00000000u
#define PCI_BAR_MEM_TYPE_64     0x00000004u

// BAR offsets
static const uint8_t pci_bar_offsets[PCI_BAR_COUNT] =
{
    PCI_BAR0,
    PCI_BAR1,
    PCI_BAR2,
    PCI_BAR3,
    PCI_BAR4,
    PCI_BAR5
};

// Configuration address
static uint32_t pci_make_config_address(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset
)
{
    uint32_t address;

    address = 0x80000000u;

    address |= (uint32_t)bus << 16;
    address |= (uint32_t)(device & 0x1Fu) << 11;
    address |= (uint32_t)(function & 0x07u) << 8;
    address |= (uint32_t)(offset & 0xFCu);

    return address;


}

// Configuration-space reads
uint32_t pci_read32(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset
)
{
    uint32_t address;

    address = pci_make_config_address(
        bus,
        device,
        function,
        offset
    );

    cpu_out32(
        PCI_CONFIG_ADDRESS,
        address
    );

    return cpu_in32(PCI_CONFIG_DATA);


}

uint16_t pci_read16(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset
)
{
    uint32_t value;
    uint8_t shift;

    value = pci_read32(
        bus,
        device,
        function,
        offset
    );

    shift = (uint8_t)((offset & 2u) * 8u);

    return (uint16_t)((value >> shift) & 0xFFFFu);

}

uint8_t pci_read8(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset
)
{
    uint32_t value;
    uint8_t shift;

    value = pci_read32(
        bus,
        device,
        function,
        offset
    );

    shift = (uint8_t)((offset & 3u) * 8u);

    return (uint8_t)((value >> shift) & 0xFFu);


}

// Configuration-space writes
static void pci_write16(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset,
    uint16_t value
)
{
    uint32_t address;

    address = pci_make_config_address(
        bus,
        device,
        function,
        offset
    );

    cpu_out32(
        PCI_CONFIG_ADDRESS,
        address
    );

    cpu_out16(
        PCI_CONFIG_DATA,
        value
    );
}

static void pci_write32(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset,
    uint32_t value
)
{
    uint32_t address;

    address = pci_make_config_address(
        bus,
        device,
        function,
        offset
    );

    cpu_out32(
        PCI_CONFIG_ADDRESS,
        address
    );

    cpu_out32(
        PCI_CONFIG_DATA,
        value
    );

}

// Device presence
bool pci_device_present(
    uint8_t bus,
    uint8_t device,
    uint8_t function
)
{
    if (device >= 32)
        return false;

    if (function >= 8)
        return false;

    return pci_read16(
        bus,
        device,
        function,
        PCI_VENDOR_ID
    ) != PCI_INVALID_VENDOR_ID;
}






static void pci_clear_bar(
    PCI_BAR *bar
)
{
    if (bar == 0)
        return;

    bar->present = false;
    bar->is_io = false;
    bar->is_64bit = false;
    bar->prefetchable = false;
    bar->base = 0;
    bar->size = 0;
}

static void pci_clear_bars(
    PCI_DEVICE *device
)
{
    uint8_t i;

    if (device == 0)
        return;

    for (i = 0; i < PCI_BAR_COUNT; ++i)
    {
        pci_clear_bar(
            &device->bars[i]
        );
    }
}

static uint8_t pci_probe_bar(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t bar_index,
    PCI_BAR *bar
)
{
    uint8_t offset;
    uint32_t original_low;
    uint32_t original_high;
    uint32_t mask_low;
    uint32_t mask_high;
    uint32_t memory_type;
    uint32_t io_base;
    uint32_t io_mask;
    uint32_t io_size;
    uint64_t base;
    uint64_t mask;
    uint64_t size;

    if (bar == 0)
        return 1;

    pci_clear_bar(bar);

    if (bar_index >= PCI_BAR_COUNT)
        return 1;

    offset = pci_bar_offsets[bar_index];

    original_low = pci_read32(
        bus,
        device,
        function,
        offset
    );

    if ((original_low & PCI_BAR_IO_BIT) != 0)
    {
        io_base = original_low & ~0x3u;

        pci_write32(
            bus,
            device,
            function,
            offset,
            0xFFFFFFFFu
        );

        io_mask = pci_read32(
            bus,
            device,
            function,
            offset
        );

        pci_write32(
            bus,
            device,
            function,
            offset,
            original_low
        );

        io_mask &= ~0x3u;

        if (io_mask == 0)
            return 1;

        io_size = (~io_mask) + 1u;

        if (io_size == 0)
            return 1;

        if ((io_size & (io_size - 1u)) != 0)
            return 1;

        if (io_base != 0 && (io_base & (io_size - 1u)) != 0)
            return 1;

        bar->present = true;
        bar->is_io = true;
        bar->is_64bit = false;
        bar->prefetchable = false;
        bar->base = (uint64_t)io_base;
        bar->size = (uint64_t)io_size;

        return 1;
    }

    memory_type = original_low & PCI_BAR_MEM_TYPE_MASK;

    if (memory_type == PCI_BAR_MEM_TYPE_64)
    {
        if (bar_index >= (PCI_BAR_COUNT - 1u))
            return 1;

        original_high = pci_read32(
            bus,
            device,
            function,
            (uint8_t)(offset + 4u)
        );

        pci_write32(
            bus,
            device,
            function,
            offset,
            0xFFFFFFFFu
        );

        pci_write32(
            bus,
            device,
            function,
            (uint8_t)(offset + 4u),
                    0xFFFFFFFFu
        );

        mask_low = pci_read32(
            bus,
            device,
            function,
            offset
        );

        mask_high = pci_read32(
            bus,
            device,
            function,
            (uint8_t)(offset + 4u)
        );

        pci_write32(
            bus,
            device,
            function,
            offset,
            original_low
        );

        pci_write32(
            bus,
            device,
            function,
            (uint8_t)(offset + 4u),
                    original_high
        );

        mask_low &= ~0xFu;

        mask =
        ((uint64_t)mask_high << 32) |
        (uint64_t)mask_low;

        if (mask == 0)
            return 2;

        size = (~mask) + 1u;

        if (size == 0)
            return 2;

        if ((size & (size - 1u)) != 0)
            return 2;

        base =
        ((uint64_t)original_high << 32) |
        (uint64_t)(original_low & ~0xFu);

        if (base != 0 && (base & (size - 1u)) != 0)
            return 2;

        bar->present = true;
        bar->is_io = false;
        bar->is_64bit = true;
        bar->prefetchable =
        (original_low & PCI_BAR_MEM_PREFETCH) != 0;
        bar->base = base;
        bar->size = size;

        return 2;
    }

    if (memory_type != PCI_BAR_MEM_TYPE_32)
        return 1;

    pci_write32(
        bus,
        device,
        function,
        offset,
        0xFFFFFFFFu
    );

    mask_low = pci_read32(
        bus,
        device,
        function,
        offset
    );

    pci_write32(
        bus,
        device,
        function,
        offset,
        original_low
    );

    mask_low &= ~0xFu;

    if (mask_low == 0)
        return 1;

    size = (uint64_t)((~mask_low) + 1u);

    if (size == 0)
        return 1;

    if ((size & (size - 1u)) != 0)
        return 1;

    base = (uint64_t)(original_low & ~0xFu);

    if (base != 0 && (base & (size - 1u)) != 0)
        return 1;

    bar->present = true;
    bar->is_io = false;
    bar->is_64bit = false;
    bar->prefetchable =
    (original_low & PCI_BAR_MEM_PREFETCH) != 0;
    bar->base = base;
    bar->size = size;

    return 1;
}

// TODO implementation does not account for BARs that are unimplemented but return special values during probing, nor does it preserve/restore things such as device-specific side effects.
static void pci_probe_bars(
    PCI_DEVICE *device
)
{
    uint8_t bar_count;
    uint8_t header_type;
    uint8_t i;
    uint8_t consumed;

    uint16_t original_command;
    uint16_t probe_command;

    if (device == 0)
        return;

    pci_clear_bars(device);

    header_type = device->header_type & 0x7Fu;

    if (header_type == PCI_HEADER_TYPE_NORMAL)
    {
        bar_count = 6;
    }
    else if (header_type == PCI_HEADER_TYPE_BRIDGE)
    {
        bar_count = 2;
    }
    else
    {
        return;
    }

    original_command = pci_read16(
        device->bus,
        device->device,
        device->function,
        PCI_COMMAND
    );

    // BUG? probing every BAR after enumeration, including BARs belonging to devices that may currently be actively used by firmware or another device state.
    probe_command =
    (uint16_t)(
        original_command &
        (uint16_t)~(
            PCI_COMMAND_IO_SPACE |
            PCI_COMMAND_MEMORY_SPACE |
            PCI_COMMAND_BUS_MASTER
        )
    );

    pci_write16(
        device->bus,
        device->device,
        device->function,
        PCI_COMMAND,
        probe_command
    );

    i = 0;

    while (i < bar_count)
    {
        consumed = pci_probe_bar(
            device->bus,
            device->device,
            device->function,
            i,
            &device->bars[i]
        );

        if (consumed == 2)
        {
            pci_clear_bar(
                &device->bars[i + 1u]
            );

            i = (uint8_t)(i + 2u);
        }
        else
        {
            ++i;
        }
    }

    pci_write16(
        device->bus,
        device->device,
        device->function,
        PCI_COMMAND,
        original_command
    );
}


static void pci_log_device(
    const PCI_DEVICE *device,
    uint32_t index
)
{
    (void)device;
    (void)index;
}

static void pci_clear_interrupt_info(
    PCI_INTERRUPT_INFO *info
)
{
    if (info == 0)
        return;

    info->mode = PCI_INTERRUPT_MODE_NONE;
    info->legacy_irq = PCI_INTERRUPT_NONE;
    info->legacy_pin = 0;
    info->vector = 0;
    info->vector_count = 0;
    info->message_address = 0;
    info->message_upper_address = 0;
    info->message_data = 0;

    info->msix_table_size = 0;
    info->msix_table_bar = 0;
    info->msix_table_offset = 0;
    info->msix_function_masked = false;
}

static void pci_clear_bus_state(void)
{
    uint16_t i;

    for (i = 0; i < PCI_MAX_BUSES; ++i)
    {
        pci_bus_state[i].visited = false;
        pci_bus_state[i].reachable = false;
    }
}





static bool pci_is_bridge(
    const PCI_DEVICE *device
)
{
    if (device == 0)
        return false;

    if ((device->header_type & 0x7Fu) != PCI_HEADER_TYPE_BRIDGE)
        return false;

    if (device->class_code != PCI_CLASS_BRIDGE)
        return false;

    if (device->subclass != PCI_SUBCLASS_PCI_TO_PCI_BRIDGE)
        return false;

    return true;
}

static bool pci_bridge_has_valid_bus_range(
    const PCI_DEVICE *device
)
{
    if (!pci_is_bridge(device))
        return false;

    if (device->secondary_bus == 0)
        return false;

    if (device->secondary_bus > device->subordinate_bus)
        return false;

    if (device->primary_bus != device->bus)
        return false;

    return true;
}


static bool pci_is_multifunction(
    uint8_t bus,
    uint8_t device
)
{
    uint8_t header_type;

    header_type = pci_read8(
        bus,
        device,
        0,
        PCI_HEADER_TYPE
    );

    return (header_type & 0x80u) != 0;
}

// Scan one PCI function.
static void pci_scan_function(
    uint8_t bus,
    uint8_t device,
    uint8_t function
)
{
    PCI_DEVICE *info;
    uint8_t header_type;

    if (!pci_device_present(
        bus,
        device,
        function))
    {
        return;
    }

    if (pci_device_count >= PCI_MAX_DEVICES)
        return;

    info = &pci_devices[pci_device_count];

    info->bus = bus;
    info->device = device;
    info->function = function;

    info->vendor_id = pci_read16(
        bus,
        device,
        function,
        PCI_VENDOR_ID
    );

    if (info->vendor_id == PCI_INVALID_VENDOR_ID)
        return;

    info->device_id = pci_read16(
        bus,
        device,
        function,
        PCI_DEVICE_ID
    );

    info->command = pci_read16(
        bus,
        device,
        function,
        PCI_COMMAND
    );

    info->status = pci_read16(
        bus,
        device,
        function,
        PCI_STATUS
    );

    info->revision_id = pci_read8(
        bus,
        device,
        function,
        PCI_REVISION_ID
    );

    info->prog_if = pci_read8(
        bus,
        device,
        function,
        PCI_PROG_IF
    );

    info->subclass = pci_read8(
        bus,
        device,
        function,
        PCI_SUBCLASS
    );

    info->class_code = pci_read8(
        bus,
        device,
        function,
        PCI_CLASS_CODE
    );

    info->cache_line_size = pci_read8(
        bus,
        device,
        function,
        PCI_CACHE_LINE_SIZE
    );

    info->latency_timer = pci_read8(
        bus,
        device,
        function,
        PCI_LATENCY_TIMER
    );

    info->header_type = pci_read8(
        bus,
        device,
        function,
        PCI_HEADER_TYPE
    );

    info->bist = pci_read8(
        bus,
        device,
        function,
        PCI_BIST
    );

    info->interrupt_line = pci_read8(
        bus,
        device,
        function,
        PCI_INTERRUPT_LINE
    );

    info->interrupt_pin = pci_read8(
        bus,
        device,
        function,
        PCI_INTERRUPT_PIN
    );

    pci_clear_interrupt_info(
        &info->interrupt
    );

    info->primary_bus = 0;
    info->secondary_bus = 0;
    info->subordinate_bus = 0;

    header_type = info->header_type & 0x7Fu;

    if (header_type == PCI_HEADER_TYPE_BRIDGE)
    {
        info->primary_bus = pci_read8(
            bus,
            device,
            function,
            0x18
        );

        info->secondary_bus = pci_read8(
            bus,
            device,
            function,
            PCI_SECONDARY_BUS
        );

        info->subordinate_bus = pci_read8(
            bus,
            device,
            function,
            PCI_SUBORDINATE_BUS
        );
    }

    pci_clear_bars(info);

    pci_log_device(
        info,
        pci_device_count
    );

    ++pci_device_count;
}





static void pci_scan_bus_recursive(
    uint8_t bus
);

static void pci_scan_downstream_buses(
    uint8_t bus
)
{
    uint32_t i;
    const PCI_DEVICE *device;

    for (i = 0; i < pci_device_count; ++i)
    {
        device = &pci_devices[i];

        if (!pci_is_bridge(device))
            continue;

        if (device->primary_bus != bus)
            continue;

        if (!pci_bridge_has_valid_bus_range(device))
            continue;

        pci_scan_bus_recursive(
            device->secondary_bus
        );
    }
}

static void pci_scan_device(
    uint8_t bus,
    uint8_t device
);

static void pci_scan_bus_recursive(
    uint8_t bus
)
{
    uint8_t device;

    if (pci_bus_state[bus].visited)
        return;

    pci_bus_state[bus].visited = true;
    pci_bus_state[bus].reachable = true;

    for (device = 0; device < 32; ++device)
    {
        pci_scan_device(
            bus,
            device
        );
    }

    pci_scan_downstream_buses(
        bus
    );
}

// Scan one PCI device.
static void pci_scan_device(
    uint8_t bus,
    uint8_t device
)
{
    uint8_t function;

    if (!pci_device_present(
        bus,
        device,
        0))
    {
        return;
    }

    pci_scan_function(
        bus,
        device,
        0
    );

    if (!pci_is_multifunction(
        bus,
        device))
    {
        return;
    }

    for (function = 1; function < 8; ++function)
    {
        pci_scan_function(
            bus,
            device,
            function
        );
    }
}

static void pci_scan_all_buses(void)
{
    pci_clear_bus_state();

    #if PCI_SCAN_MODE == PCI_SCAN_MODE_TOPOLOGY

    pci_scan_bus_recursive(0);

    #elif PCI_SCAN_MODE == PCI_SCAN_MODE_ALL_BUSES

    {
        uint16_t bus;
        uint8_t device;

        for (bus = 0; bus < PCI_MAX_BUSES; ++bus)
        {
            if (pci_bus_state[bus].visited)
                continue;

            pci_bus_state[bus].visited = true;
            pci_bus_state[bus].reachable = true;

            for (device = 0; device < 32; ++device)
            {
                pci_scan_device(
                    (uint8_t)bus,
                                device
                );
            }
        }
    }

    #endif
}

static void pci_validate_bridge_topology(void)
{
    uint32_t i;
    const PCI_DEVICE *device;

    for (i = 0; i < pci_device_count; ++i)
    {
        device = &pci_devices[i];

        if (!pci_is_bridge(device))
            continue;

        if (device->secondary_bus == 0)
        {
            kprintf(
                "PCI: bridge %02X:%02X.%u has secondary bus 00\n",
                device->bus,
                device->device,
                device->function
            );

            continue;
        }

        if (device->secondary_bus > device->subordinate_bus)
        {
            kprintf(
                "PCI: bridge %02X:%02X.%u invalid buses %02X-%02X\n",
                device->bus,
                device->device,
                device->function,
                device->secondary_bus,
                device->subordinate_bus
            );
        }
    }
}

static const PCI_DEVICE *pci_find_bridge_for_bus(
    uint8_t bus
)
{
    uint32_t i;
    const PCI_DEVICE *device;

    if (bus == 0)
        return 0;

    for (i = 0; i < pci_device_count; ++i)
    {
        device = &pci_devices[i];

        if (!pci_is_bridge(device))
            continue;

        if (device->secondary_bus > bus)
            continue;

        if (device->subordinate_bus < bus)
            continue;

        return device;
    }

    return 0;
}

static bool pci_validate_topology(void)
{
    uint32_t i;
    const PCI_DEVICE *device;
    const PCI_DEVICE *parent;

    for (i = 0; i < pci_device_count; ++i)
    {
        device = &pci_devices[i];

        if (device->bus == 0)
            continue;

        parent = pci_find_bridge_for_bus(
            device->bus
        );

        if (parent == 0)
            return false;

        if (device->bus < parent->secondary_bus ||
            device->bus > parent->subordinate_bus)
        {
            return false;
        }
    }

    return true;
}

// static void pci_raw_scan_all_buses(void)
// {
//     uint16_t bus;
//     uint8_t device;
//     uint8_t function;
//     uint8_t header_type;
//     uint16_t vendor_id;
//
//     pci_raw_device_count = 0;
//
//     for (bus = 0; bus < PCI_MAX_BUSES; ++bus)
//     {
//         for (device = 0; device < 32; ++device)
//         {
//             vendor_id = pci_read16(
//                 (uint8_t)bus,
//                 device,
//                 0,
//                 PCI_VENDOR_ID
//             );
//
//             if (vendor_id == PCI_INVALID_VENDOR_ID)
//                 continue;
//
//             header_type = pci_read8(
//                 (uint8_t)bus,
//                 device,
//                 0,
//                 PCI_HEADER_TYPE
//             );
//
//             for (function = 0; function < 8; ++function)
//             {
//                 if (function != 0 &&
//                     (header_type & 0x80u) == 0)
//                 {
//                     break;
//                 }
//
//                 vendor_id = pci_read16(
//                     (uint8_t)bus,
//                     device,
//                     function,
//                     PCI_VENDOR_ID
//                 );
//
//                 if (vendor_id == PCI_INVALID_VENDOR_ID)
//                     continue;
//
//                 if (pci_raw_device_count >= PCI_RAW_SCAN_MAX_DEVICES)
//                     return;
//
//                 pci_raw_devices[pci_raw_device_count].bus =
//                     (uint8_t)bus;
//
//                 pci_raw_devices[pci_raw_device_count].device =
//                     device;
//
//                 pci_raw_devices[pci_raw_device_count].function =
//                     function;
//
//                 pci_raw_devices[pci_raw_device_count].vendor_id =
//                     vendor_id;
//
//                 pci_raw_devices[pci_raw_device_count].device_id =
//                     pci_read16(
//                         (uint8_t)bus,
//                         device,
//                         function,
//                         PCI_DEVICE_ID
//                     );
//
//                 ++pci_raw_device_count;
//             }
//         }
//     }
// }

void pci_init(void)
{
    uint32_t i;

    pci_device_count = 0;

    //pci_device_storage.guard_low = PCI_GUARD_LOW;
    //pci_device_storage.guard_high = PCI_GUARD_HIGH;

    pci_clear_bus_state();

    for (i = 0; i < PCI_MAX_DEVICES; ++i)
    {
        pci_interrupt_modes[i] = PCI_INTERRUPT_MODE_NONE;
    }

    //if (!pci_check_guards())    return; // 🛡️

    if (pci_read16(
        0,
        0,
        0,
        PCI_VENDOR_ID
    ) == PCI_INVALID_VENDOR_ID)
    {
        return;
    }

    // #if PCI_ENABLE_RAW_SCAN
    // pci_raw_scan_all_buses();
    // #endif

    pci_scan_all_buses();

    pci_validate_bridge_topology();

    pci_validate_topology();

    #if PCI_ENABLE_BAR_PROBING
    for (i = 0; i < pci_device_count; ++i)
    {
        pci_probe_bars(
            &pci_devices[i]
        );
    }
    #endif

    //pci_check_guards();
}


//BEGIN DATABASE API
uint32_t pci_get_device_count(void)
{
    return pci_device_count;
}

const PCI_DEVICE *pci_get_device(uint32_t index)
{
    if (index >= pci_device_count)  return 0;

    return &pci_devices[index];
}

const char *pci_get_class_name(
    uint8_t class_code
)
{
    switch (class_code)
    {
        case PCI_CLASS_UNCLASSIFIED:
            return "Unclassified";

        case PCI_CLASS_MASS_STORAGE:
            return "Mass Storage";

        case PCI_CLASS_NETWORK:
            return "Network";

        case PCI_CLASS_DISPLAY:
            return "Display";

        case PCI_CLASS_MULTIMEDIA:
            return "Multimedia";

        case PCI_CLASS_MEMORY:
            return "Memory";

        case PCI_CLASS_BRIDGE:
            return "Bridge";

        case PCI_CLASS_SIMPLE_COMM:
            return "Simple Communication";

        case PCI_CLASS_BASE_SYSTEM:
            return "Base System";

        case PCI_CLASS_INPUT:
            return "Input";

        case PCI_CLASS_DOCKING:
            return "Docking";

        case PCI_CLASS_PROCESSOR:
            return "Processor";

        case PCI_CLASS_SERIAL_BUS:
            return "Serial Bus";

        case PCI_CLASS_WIRELESS:
            return "Wireless";

        case PCI_CLASS_INTELLIGENT_IO:
            return "Intelligent I/O";

        case PCI_CLASS_SATELLITE:
            return "Satellite";

        case PCI_CLASS_CRYPTO:
            return "Encryption";

        case PCI_CLASS_SIGNAL_PROCESSING:
            return "Signal Processing";

        default:
            return "Unknown";
    }
}
//END DATABASE API

// Device/class matching
bool pci_class_match(
    const PCI_DEVICE *device,
    uint8_t class_code,
    uint8_t subclass,
    uint8_t prog_if
)
{
    if (device == 0)
        return false;

    if (device->class_code != class_code)
        return false;

    if (device->subclass != subclass)
        return false;

    if (device->prog_if != prog_if)
        return false;

    return true;
}

bool pci_class_match_any_prog_if(
    const PCI_DEVICE *device,
    uint8_t class_code,
    uint8_t subclass
)
{
    if (device == 0)
        return false;

    if (device->class_code != class_code)
        return false;

    if (device->subclass != subclass)
        return false;

    return true;
}

// Device lookup
const PCI_DEVICE *pci_find_class(
    uint8_t class_code,
    uint8_t subclass,
    uint8_t prog_if
)
{
    uint32_t i;

    for (i = 0; i < pci_device_count; ++i)
    {
        if (pci_class_match(
            &pci_devices[i],
            class_code,
            subclass,
            prog_if))
        {
            return &pci_devices[i];
        }
    }

    return 0;
}

const PCI_DEVICE *pci_find_class_any_prog_if(
    uint8_t class_code,
    uint8_t subclass
)
{
    uint32_t i;

    for (i = 0; i < pci_device_count; ++i)
    {
        if (pci_class_match_any_prog_if(
            &pci_devices[i],
            class_code,
            subclass))
        {
            return &pci_devices[i];
        }
    }

    return 0;
}

// BAR access API
const PCI_BAR *pci_get_bar(
    const PCI_DEVICE *device,
    uint8_t bar_index
)
{
    if (device == 0)
        return 0;

    if (bar_index >= PCI_BAR_COUNT)
        return 0;

    if (!device->bars[bar_index].present)
        return 0;

    return &device->bars[bar_index];
}

bool pci_bar_is_usable(
    const PCI_BAR *bar
)
{
    if (bar == 0)
        return false;

    if (!bar->present)
        return false;

    if (bar->size == 0)
        return false;

    if (bar->is_io)
    {
        // reject; cause 32-bit OS.
        if (bar->base > 0xFFFFFFFFull)
            return false;

        return true;
    }

    if (bar->base > 0xFFFFFFFFull)
        return false;

    if (bar->size > 0x100000000ull)
        return false;

    if ((bar->base + bar->size) < bar->base)
        return false;

    // For this OS, an MMIO BAR above 4 GiB simply isn't usable. That is a policy decision, not a PCI limitation.
    if ((bar->base + bar->size) > 0x100000000ull)
        return false;

    return true;
}



static bool pci_capability_pointer_valid(
    uint8_t offset
)
{
    /*
     * Conventional PCI capabilities begin at 0x40.
     */
    if (offset < 0x40u)
        return false;

    /*
     * Capability pointers are DWORD aligned.
     */
    if ((offset & 0x03u) != 0)
        return false;

    /*
     * 0xFC is the last valid DWORD-aligned capability offset
     * in the conventional 256-byte PCI configuration space.
     */
    if (offset > 0xFCu)
        return false;

    return true;
}

bool pci_find_capability(
    const PCI_DEVICE *device,
    uint8_t capability_id,
    uint8_t *offset
)
{
    uint16_t status;
    uint8_t current;
    uint8_t next;
    uint16_t guard;

    if (device == 0)
        return false;

    if (offset == 0)
        return false;

    status = pci_read16(
        device->bus,
        device->device,
        device->function,
        PCI_STATUS
    );

    if ((status & PCI_STATUS_CAPABILITIES) == 0)
        return false;

    current = pci_read8(
        device->bus,
        device->device,
        device->function,
        PCI_CAPABILITY_POINTER
    );

    /*
     * Conventional PCI capability lists cannot contain more than
     * 48 DWORD-aligned capability positions between 0x40 and 0xFC.
     *
     * The guard is therefore primarily protection against malformed
     * hardware/configuration-space loops.
     */
    // TODO Overkill? parser might reject an unusually long but technically possible capability chain. -> bool visited[64]; ?
    for (guard = 0; guard < 48; ++guard)
    {
        if (current == 0)
            return false;

        if (!pci_capability_pointer_valid(current))
            return false;

        if (pci_read8(
            device->bus,
            device->device,
            device->function,
            current
        ) == capability_id)
        {
            *offset = current;
            return true;
        }

        next = pci_read8(
            device->bus,
            device->device,
            device->function,
            (uint8_t)(current + 1u)
        );

        /*
         * A self-loop is malformed.
         */
        if (next == current)
            return false;

        /*
         * Zero terminates the list.
         */
        if (next == 0)
            return false;

        /*
         * Validate the next pointer before continuing.
         */
        if (!pci_capability_pointer_valid(next))
            return false;

        current = next;
    }

    return false;
}


// wrapper
bool pci_get_capability(
    const PCI_DEVICE *device,
    uint8_t capability_id,
    PCI_CAPABILITY *capability
)
{
    uint8_t offset;

    if (capability == 0)
        return false;

    if (!pci_find_capability(
        device,
        capability_id,
        &offset))
    {
        return false;
    }

    capability->offset = offset;
    capability->id = capability_id;

    return true;
}

// PCI COMMAND control; use from drivers

uint16_t pci_get_command(
    const PCI_DEVICE *device
)
{
    if (device == 0)
        return 0;

    return pci_read16(
        device->bus,
        device->device,
        device->function,
        PCI_COMMAND
    );
}

void pci_set_command(
    const PCI_DEVICE *device,
    uint16_t command
)
{
    if (device == 0)
        return;

    pci_write16(
        device->bus,
        device->device,
        device->function,
        PCI_COMMAND,
        command
    );
}

void pci_enable_io(
    const PCI_DEVICE *device
)
{
    uint16_t command;

    command = pci_get_command(device);
    command |= PCI_COMMAND_IO_SPACE;
    pci_set_command(device, command);
}

void pci_disable_io(
    const PCI_DEVICE *device
)
{
    uint16_t command;

    command = pci_get_command(device);
    command &= (uint16_t)~PCI_COMMAND_IO_SPACE;
    pci_set_command(device, command);
}

void pci_enable_memory(
    const PCI_DEVICE *device
)
{
    uint16_t command;

    command = pci_get_command(device);
    command |= PCI_COMMAND_MEMORY_SPACE;
    pci_set_command(device, command);
}

void pci_disable_memory(
    const PCI_DEVICE *device
)
{
    uint16_t command;

    command = pci_get_command(device);
    command &= (uint16_t)~PCI_COMMAND_MEMORY_SPACE;
    pci_set_command(device, command);
}

void pci_enable_bus_master(
    const PCI_DEVICE *device
)
{
    uint16_t command;

    command = pci_get_command(device);
    command |= PCI_COMMAND_BUS_MASTER;
    pci_set_command(device, command);
}

void pci_disable_bus_master(
    const PCI_DEVICE *device
)
{
    uint16_t command;

    command = pci_get_command(device);
    command &= (uint16_t)~PCI_COMMAND_BUS_MASTER;
    pci_set_command(device, command);
}

void pci_enable_device(
    const PCI_DEVICE *device
)
{
    uint16_t command;
    uint8_t i;

    if (device == 0)
        return;

    command = pci_get_command(device);

    for (i = 0; i < PCI_BAR_COUNT; ++i)
    {
        if (!device->bars[i].present)
            continue;

        if (device->bars[i].is_io)
            command |= PCI_COMMAND_IO_SPACE;
        else
            command |= PCI_COMMAND_MEMORY_SPACE;
    }

    command |= PCI_COMMAND_BUS_MASTER;

    pci_set_command(
        device,
        command
    );
}

void pci_disable_device(
    const PCI_DEVICE *device
)
{
    uint16_t command;

    if (device == 0)
        return;

    command = pci_get_command(device);

    command &= (uint16_t)~PCI_COMMAND_IO_SPACE;
    command &= (uint16_t)~PCI_COMMAND_MEMORY_SPACE;
    command &= (uint16_t)~PCI_COMMAND_BUS_MASTER;

    pci_set_command(
        device,
        command
    );
}

// COMMAND state helpers

bool pci_has_io(
    const PCI_DEVICE *device
)
{
    if (device == 0)
        return false;

    return (pci_get_command(device) &
    PCI_COMMAND_IO_SPACE) != 0;
}

bool pci_has_memory(
    const PCI_DEVICE *device
)
{
    if (device == 0)
        return false;

    return (pci_get_command(device) &
    PCI_COMMAND_MEMORY_SPACE) != 0;
}

bool pci_has_bus_master(
    const PCI_DEVICE *device
)
{
    if (device == 0)
        return false;

    return (pci_get_command(device) &
    PCI_COMMAND_BUS_MASTER) != 0;
}

// IRQ access
uint8_t pci_get_irq_line(
    const PCI_DEVICE *device
)
{
    if (device == 0)
        return PCI_INTERRUPT_NONE;

    return pci_read8(
        device->bus,
        device->device,
        device->function,
        PCI_INTERRUPT_LINE
    );
}

uint8_t pci_get_irq_pin(
    const PCI_DEVICE *device
)
{
    if (device == 0)
        return 0;

    return pci_read8(
        device->bus,
        device->device,
        device->function,
        PCI_INTERRUPT_PIN
    );
}

bool pci_get_msi(
    const PCI_DEVICE *device,
    PCI_MSI *msi
)
{
    uint8_t offset;
    uint16_t control;

    if (device == 0)
        return false;

    if (msi == 0)
        return false;

    /*
     * Clear the complete structure first so that a failed
     * capability lookup leaves a predictable result.
     */
    msi->present = false;
    msi->enabled = false;
    msi->is_64bit = false;
    msi->per_vector_masking = false;

    msi->offset = 0;

    msi->multiple_message_capable = 0;
    msi->multiple_message_enable = 0;

    msi->multiple_message_capable_count = 0;
    msi->multiple_message_enable_count = 0;

    msi->message_address = 0;
    msi->message_upper_address = 0;
    msi->message_data = 0;

    /*
     * Locate the MSI capability.
     */
    if (!pci_find_capability(
        device,
        PCI_CAP_MSI,
        &offset))
    {
        return false;
    }

    /*
     * Read MSI Message Control.
     */
    control = pci_read16(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(
            offset +
            PCI_MSI_CONTROL_OFFSET
        )
    );

    msi->present = true;

    msi->enabled =
    (control & PCI_MSI_CONTROL_ENABLE) != 0;

    msi->is_64bit =
    (control & PCI_MSI_CONTROL_64BIT) != 0;

    msi->per_vector_masking =
    (control & PCI_MSI_CONTROL_MASKING) != 0;

    msi->offset = offset;

    /*
     * Multiple Message Capable:
     *
     * Bits 3:1
     *
     * 0 = 1 message
     * 1 = 2 messages
     * 2 = 4 messages
     * ...
     *
     * This is a capability reported by the device.
     */
    msi->multiple_message_capable =
    (uint8_t)(
        (control & PCI_MSI_CONTROL_MMC_MASK) >>
        PCI_MSI_CONTROL_MMC_SHIFT
    );

    /*
     * Multiple Message Enable:
     *
     * Bits 6:4
     *
     * This is the number of messages currently enabled,
     * encoded in the same logarithmic form.
     */
    msi->multiple_message_enable =
    (uint8_t)(
        (control & PCI_MSI_CONTROL_MME_MASK) >>
        PCI_MSI_CONTROL_MME_SHIFT
    );

    /*
     * Decode the PCI-encoded values into actual message counts.
     *
     * 0 -> 1
     * 1 -> 2
     * 2 -> 4
     * ...
     *
     * The fields are three bits wide, so values 0..7 are valid.
     */
    msi->multiple_message_capable_count =
    (uint8_t)(
        1u <<
        msi->multiple_message_capable
    );

    msi->multiple_message_enable_count =
    (uint8_t)(
        1u <<
        msi->multiple_message_enable
    );

    /*
     * MSI message address.
     */
    msi->message_address = pci_read32(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(
            offset +
            PCI_MSI_ADDRESS_OFFSET
        )
    );

    if (msi->is_64bit)
    {
        /*
         * 64-bit MSI capability.
         */
        msi->message_upper_address =
        pci_read32(
            device->bus,
            device->device,
            device->function,
            (uint8_t)(
                offset +
                PCI_MSI_UPPER_ADDRESS_OFFSET
            )
        );

        msi->message_data =
        pci_read16(
            device->bus,
            device->device,
            device->function,
            (uint8_t)(
                offset +
                PCI_MSI_DATA_OFFSET_64
            )
        );
    }
    else
    {
        /*
         * 32-bit MSI capability.
         */
        msi->message_upper_address = 0;

        msi->message_data =
        pci_read16(
            device->bus,
            device->device,
            device->function,
            (uint8_t)(
                offset +
                PCI_MSI_DATA_OFFSET_32
            )
        );
    }

    return true;
}

// MSI-X discovery
bool pci_get_msix(
    const PCI_DEVICE *device,
    PCI_MSIX *msix
)
{
    uint8_t offset;
    uint16_t control;
    uint32_t table;
    uint32_t pba;

    if (device == 0)
        return false;

    if (msix == 0)
        return false;

    msix->present = false;
    msix->enabled = false;
    msix->function_masked = false;
    msix->offset = 0;
    msix->table_size = 0;
    msix->table_bar = 0;
    msix->table_offset = 0;
    msix->pba_bar = 0;
    msix->pba_offset = 0;

    if (!pci_find_capability(
        device,
        PCI_CAP_MSIX,
        &offset))
    {
        return false;
    }

    control = pci_read16(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(offset + PCI_MSIX_CONTROL_OFFSET)
    );

    table = pci_read32(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(offset + PCI_MSIX_TABLE_OFFSET)
    );

    pba = pci_read32(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(offset + PCI_MSIX_PBA_OFFSET)
    );

    msix->present = true;
    msix->enabled =
    (control & PCI_MSIX_CONTROL_ENABLE) != 0;

    msix->function_masked =
    (control & PCI_MSIX_CONTROL_FUNCTION_MASK) != 0;

    msix->offset = offset;

    msix->table_size =
    (uint16_t)(
        (control & PCI_MSIX_CONTROL_TABLE_SIZE_MASK) + 1u
    );

    msix->table_bar =
    (uint8_t)(table & PCI_MSIX_TABLE_BIR_MASK);

    msix->table_offset =
    table & PCI_MSIX_TABLE_OFFSET_MASK;

    msix->pba_bar =
    (uint8_t)(pba & PCI_MSIX_TABLE_BIR_MASK);

    msix->pba_offset =
    pba & PCI_MSIX_TABLE_OFFSET_MASK;

    return true;
}

// Capability helpers
bool pci_msi_supported(
    const PCI_DEVICE *device
)
{
    PCI_MSI msi;

    return pci_get_msi(
        device,
        &msi
    );
}

bool pci_msix_supported(
    const PCI_DEVICE *device
)
{
    PCI_MSIX msix;

    return pci_get_msix(
        device,
        &msix
    );
}

uint8_t pci_msi_get_vector_count(
    const PCI_DEVICE *device
)
{
    PCI_MSI msi;

    if (!pci_get_msi(
        device,
        &msi))
    {
        return 0;
    }

    return msi.multiple_message_capable_count;
}

uint16_t pci_msix_get_table_size(
    const PCI_DEVICE *device
)
{
    PCI_MSIX msix;

    if (!pci_get_msix(device, &msix))
        return 0;

    return msix.table_size;
}



// PCI interrupt bookkeeping
static int32_t pci_find_device_index(
    const PCI_DEVICE *device
)
{
    uint32_t i;

    if (device == 0)
        return -1;

    for (i = 0; i < pci_device_count; ++i)
    {
        if (&pci_devices[i] == device)
            return (int32_t)i;
    }

    return -1;
}

static void pci_set_interrupt_mode(
    const PCI_DEVICE *device,
    PCI_INTERRUPT_MODE mode
)
{
    int32_t index;

    index = pci_find_device_index(device);

    if (index < 0)
        return;

    pci_interrupt_modes[index] = mode;
}


bool pci_msi_enable(
    const PCI_DEVICE *device,
    uint8_t vector,
    uint32_t message_address,
    uint32_t message_upper_address,
    uint16_t message_data
)
{
    uint8_t offset;
    uint16_t control;
    uint16_t command;

    if (device == 0)
        return false;

    /*
     * Current implementation supports exactly one MSI vector.
     *
     * The vector is the kernel interrupt/vector number and is not
     * encoded into the PCI MSI capability itself.
     */
    if (vector != 0)
        return false;

    if (!pci_find_capability(
        device,
        PCI_CAP_MSI,
        &offset))
    {
        return false;
    }

    control = pci_read16(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(
            offset +
            PCI_MSI_CONTROL_OFFSET
        )
    );

    /*
     * Disable MSI while modifying the message address/data.
     */
    control &= (uint16_t)~PCI_MSI_CONTROL_ENABLE;

    pci_write16(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(
            offset +
            PCI_MSI_CONTROL_OFFSET
        ),
        control
    );

    /*
     * MSI message address is always present.
     */
    pci_write32(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(
            offset +
            PCI_MSI_ADDRESS_OFFSET
        ),
        message_address
    );

    if ((control & PCI_MSI_CONTROL_64BIT) != 0)
    {
        /*
         * 64-bit MSI capability.
         */
        pci_write32(
            device->bus,
            device->device,
            device->function,
            (uint8_t)(
                offset +
                PCI_MSI_UPPER_ADDRESS_OFFSET
            ),
            message_upper_address
        );

        pci_write16(
            device->bus,
            device->device,
            device->function,
            (uint8_t)(
                offset +
                PCI_MSI_DATA_OFFSET_64
            ),
            message_data
        );
    }
    else
    {
        /*
         * 32-bit MSI capability.
         *
         * The upper address supplied by the caller is ignored.
         */
        pci_write16(
            device->bus,
            device->device,
            device->function,
            (uint8_t)(
                offset +
                PCI_MSI_DATA_OFFSET_32
            ),
            message_data
        );
    }

    /*
     * Enable MSI.
     */
    control |= PCI_MSI_CONTROL_ENABLE;

    pci_write16(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(
            offset +
            PCI_MSI_CONTROL_OFFSET
        ),
        control
    );

    /*
     * Disable legacy INTx while using MSI.
     */
    command = pci_get_command(device);

    command |= PCI_COMMAND_INT_DISABLE;

    pci_write16(
        device->bus,
        device->device,
        device->function,
        PCI_COMMAND,
        command
    );

    /*
     * Keep software bookkeeping synchronized with hardware.
     *
     * This makes pci_msi_enable() safe as a public API instead of
     * requiring callers to additionally call
     * pci_set_interrupt_mode().
     */
    pci_set_interrupt_mode(
        device,
        PCI_INTERRUPT_MODE_MSI
    );

    return true;
}

bool pci_msi_enable_multiple(
    const PCI_DEVICE *device,
    const PCI_MSI_VECTOR *vectors,
    uint8_t vector_count
)
{
    PCI_MSI msi;
    uint8_t offset;
    uint16_t control;
    uint8_t mme;
    uint8_t i;

    if (device == 0)
        return false;

    if (vectors == 0)
        return false;

    if (vector_count == 0)
        return false;

    /*
     * MSI supports a power-of-two number of messages.
     */
    if ((vector_count &
        (uint8_t)(vector_count - 1u)) != 0)
    {
        return false;
    }

    /*
     * Read the MSI capability and obtain the device's
     * Multiple Message Capable value.
     */
    if (!pci_get_msi(
        device,
        &msi))
    {
        return false;
    }

    if (vector_count > PCI_MSI_MAX_VECTORS)
        return false;

    /*
     * The requested number of messages cannot exceed what
     * the device reports it can support.
     */
    if (vector_count >
        msi.multiple_message_capable_count)
    {
        return false;
    }

    /*
     * Convert the requested vector count into the PCI
     * logarithmic MME encoding:
     *
     *   1 -> 0
     *   2 -> 1
     *   4 -> 2
     *   8 -> 3
     *   ...
     */
    mme = 0;

    i = vector_count;

    while (i > 1u)
    {
        i >>= 1;
        ++mme;
    }

    offset = msi.offset;

    /*
     * Read the current MSI Message Control register.
     */
    control = pci_read16(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(
            offset +
            PCI_MSI_CONTROL_OFFSET
        )
    );

    /*
     * Disable MSI while changing the MSI configuration.
     */
    control &= (uint16_t)~PCI_MSI_CONTROL_ENABLE;

    pci_write16(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(
            offset +
            PCI_MSI_CONTROL_OFFSET
        ),
        control
    );

    /*
     * Program Multiple Message Enable.
     *
     * IMPORTANT:
     *
     * MMC describes the maximum supported number of messages.
     * MME describes the number currently enabled.
     *
     * They must not use the same mask.
     */
    control &= (uint16_t)~PCI_MSI_CONTROL_MME_MASK;

    control |= (uint16_t)(
        ((uint16_t)mme <<
        PCI_MSI_CONTROL_MME_SHIFT) &
        PCI_MSI_CONTROL_MME_MASK
    );

    /*
     * MSI uses one message address/data pair.
     *
     * With multiple MSI messages, the PCI/MSI mechanism derives
     * the individual message vectors from the programmed
     * message data according to the MSI rules.
     *
     * Therefore this loop must NOT write a separate address/data
     * pair for every vector.
     *
     * The caller must supply a compatible base MSI message in
     * vectors[0].
     */
    pci_write32(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(
            offset +
            PCI_MSI_ADDRESS_OFFSET
        ),
        vectors[0].message_address
    );

    if (msi.is_64bit)
    {
        /*
         * 64-bit MSI.
         */
        pci_write32(
            device->bus,
            device->device,
            device->function,
            (uint8_t)(
                offset +
                PCI_MSI_UPPER_ADDRESS_OFFSET
            ),
            vectors[0].message_upper_address
        );

        pci_write16(
            device->bus,
            device->device,
            device->function,
            (uint8_t)(
                offset +
                PCI_MSI_DATA_OFFSET_64
            ),
            vectors[0].message_data
        );
    }
    else
    {
        /*
         * 32-bit MSI.
         *
         * message_upper_address is ignored.
         */
        pci_write16(
            device->bus,
            device->device,
            device->function,
            (uint8_t)(
                offset +
                PCI_MSI_DATA_OFFSET_32
            ),
            vectors[0].message_data
        );
    }

    /*
     * Enable MSI with the requested number of messages.
     */
    control |= PCI_MSI_CONTROL_ENABLE;

    pci_write16(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(
            offset +
            PCI_MSI_CONTROL_OFFSET
        ),
        control
    );

    /*
     * Disable legacy INTx while MSI is active.
     */
    pci_write16(
        device->bus,
        device->device,
        device->function,
        PCI_COMMAND,
        (uint16_t)(
            pci_get_command(device) |
            PCI_COMMAND_INT_DISABLE
        )
    );

    /*
     * Keep software interrupt state synchronized with hardware.
     */
    pci_set_interrupt_mode(
        device,
        PCI_INTERRUPT_MODE_MSI
    );

    return true;
}

// MSI disable
void pci_msi_disable(
    const PCI_DEVICE *device
)
{
    uint8_t offset;
    uint16_t control;

    if (device == 0)
        return;

    if (!pci_find_capability(
        device,
        PCI_CAP_MSI,
        &offset))
    {
        return;
    }

    control = pci_read16(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(offset + PCI_MSI_CONTROL_OFFSET)
    );

    control &= (uint16_t)~PCI_MSI_CONTROL_ENABLE;

    pci_write16(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(offset + PCI_MSI_CONTROL_OFFSET),
                control
    );
}

//TODO check the PBA BAR/offset too.
bool pci_msix_enable(
    const PCI_DEVICE *device,
    PCI_MMIO_MAP map,
    PCI_MMIO_UNMAP unmap,
    const PCI_MSI_VECTOR *vectors,
    uint16_t vector_count
)
{
    PCI_MSIX msix;
    const PCI_BAR *bar;

    uint8_t offset;
    uint16_t control;
    uint16_t i;

    uint64_t table_physical;
    uint32_t table_size;

    volatile uint32_t *table;
    uint32_t entry_offset;

    if (device == 0)
        return false;

    if (map == 0)
        return false;

    if (unmap == 0)
        return false;

    if (vectors == 0)
        return false;

    if (vector_count == 0)
        return false;

    /*
     * Read the MSI-X capability.
     */
    if (!pci_get_msix(
        device,
        &msix))
    {
        return false;
    }

    /*
     * The requested number of vectors must fit inside
     * the MSI-X table.
     */
    if (vector_count > msix.table_size)
        return false;

    /*
     * The MSI-X table must reside in an MMIO BAR.
     */
    bar = pci_get_bar(
        device,
        msix.table_bar
    );

    if (!pci_bar_is_usable(bar))
        return false;

    if (bar->is_io)
        return false;

    /*
     * MSI-X Table Size is an 11-bit field and therefore
     * cannot exceed 2048 entries.
     *
     * PCI_MSIX_ENTRY_SIZE is 16 bytes, so the maximum
     * possible table size is only 32768 bytes.
     *
     * No uint32_t multiplication overflow check is
     * necessary here.
     */
    table_size =
        (uint32_t)msix.table_size *
        PCI_MSIX_ENTRY_SIZE;

    /*
     * The table offset must be inside the BAR.
     */
    if ((uint64_t)msix.table_offset >
        bar->size)
    {
        return false;
    }

    /*
     * The complete MSI-X table must fit inside the BAR.
     */
    if ((uint64_t)table_size >
        (bar->size -
         (uint64_t)msix.table_offset))
    {
        return false;
    }

    /*
     * MSI-X table entries are 16-byte aligned.
     */
    if ((msix.table_offset &
        (PCI_MSIX_ENTRY_SIZE - 1u)) != 0)
    {
        return false;
    }

    /*
     * Calculate the physical address of the MSI-X table.
     *
     * pci_bar_is_usable() has already guaranteed that the BAR
     * is within the address range supported by this OS.
     */
    table_physical =
        bar->base +
        (uint64_t)msix.table_offset;

    /*
     * Map the complete MSI-X table.
     */
    table = (volatile uint32_t *)map(
        table_physical,
        table_size
    );

    if (table == 0)
        return false;

    offset = msix.offset;

    /*
     * Read the current MSI-X control register.
     */
    control = pci_read16(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(
            offset +
            PCI_MSIX_CONTROL_OFFSET
        )
    );

    /*
     * Mask the entire MSI-X function while the table
     * is being modified.
     *
     * Also explicitly disable MSI-X before programming
     * the table.
     */
    control |= PCI_MSIX_CONTROL_FUNCTION_MASK;

    control &= (uint16_t)~PCI_MSIX_CONTROL_ENABLE;

    pci_write16(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(
            offset +
            PCI_MSIX_CONTROL_OFFSET
        ),
        control
    );

    /*
     * Program each requested MSI-X vector.
     *
     * Each table entry is:
     *
     *   +0x00  Message Address Low
     *   +0x04  Message Address High
     *   +0x08  Message Data
     *   +0x0C  Vector Control
     */
    for (i = 0; i < vector_count; ++i)
    {
        entry_offset =
            (uint32_t)i *
            PCI_MSIX_ENTRY_SIZE;

        /*
         * Message Address Low.
         */
        table[
            (entry_offset +
             PCI_MSIX_ENTRY_ADDRESS) >> 2
        ] = vectors[i].message_address;

        /*
         * Message Address High.
         */
        table[
            (entry_offset +
             PCI_MSIX_ENTRY_UPPER_ADDRESS) >> 2
        ] = vectors[i].message_upper_address;

        /*
         * Message Data.
         */
        table[
            (entry_offset +
             PCI_MSIX_ENTRY_DATA) >> 2
        ] = vectors[i].message_data;

        /*
         * Clear the per-vector Mask bit.
         *
         * A value of zero means the vector is unmasked.
         */
        table[
            (entry_offset +
             PCI_MSIX_ENTRY_VECTOR_CONTROL) >> 2
        ] = 0;
    }

    /*
     * Enable MSI-X and remove the function-wide mask.
     */
    control |= PCI_MSIX_CONTROL_ENABLE;

    control &= (uint16_t)~PCI_MSIX_CONTROL_FUNCTION_MASK;

    pci_write16(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(
            offset +
            PCI_MSIX_CONTROL_OFFSET
        ),
        control
    );

    /*
     * Disable legacy INTx while using MSI-X.
     */
    pci_write16(
        device->bus,
        device->device,
        device->function,
        PCI_COMMAND,
        (uint16_t)(
            pci_get_command(device) |
            PCI_COMMAND_INT_DISABLE
        )
    );

    /*
     * The MSI-X table has been programmed.
     *
     * The hardware uses the table in the BAR; it does not
     * require our virtual mapping to remain active merely
     * because MSI-X is enabled.
     *
     * TODO: might need to map it again later..?
     */
    unmap(
        (void *)table,
        table_size
    );

    /*
     * Keep software state synchronized with hardware state.
     */
    pci_set_interrupt_mode(
        device,
        PCI_INTERRUPT_MODE_MSIX
    );

    return true;
}


void pci_msix_disable(
    const PCI_DEVICE *device,
    PCI_MMIO_MAP map,
    PCI_MMIO_UNMAP unmap
)
{
    PCI_MSIX msix;
    uint16_t control;

    /*
     * The current MSI-X disable operation only touches the
     * capability register, so mapping callbacks are not required.
     *
     * Keep the parameters for API compatibility.
     */
    (void)map;
    (void)unmap;

    if (device == 0)
        return;

    if (!pci_get_msix(
        device,
        &msix))
    {
        return;
    }

    control = pci_read16(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(
            msix.offset +
            PCI_MSIX_CONTROL_OFFSET
        )
    );

    /*
     * Disable MSI-X and mask the entire function.
     *
     * Leaving Function Mask asserted while disabled is a safe
     * state and prevents accidental MSI-X delivery during a
     * subsequent transition.
     */
    control &= (uint16_t)~PCI_MSIX_CONTROL_ENABLE;
    control |= PCI_MSIX_CONTROL_FUNCTION_MASK;

    pci_write16(
        device->bus,
        device->device,
        device->function,
        (uint8_t)(
            msix.offset +
            PCI_MSIX_CONTROL_OFFSET
        ),
        control
    );

    /*
     * If MSI-X was the software-selected interrupt mode, clear it.
     *
     * pci_interrupt_disable() also does this, but this makes the
     * standalone API internally consistent.
     */
    if (pci_get_interrupt_mode(device) ==
        PCI_INTERRUPT_MODE_MSIX)
    {
        pci_set_interrupt_mode(
            device,
            PCI_INTERRUPT_MODE_NONE
        );
    }
}


void pci_interrupt_disable(
    const PCI_DEVICE *device
)
{
    uint16_t command;

    if (device == 0)
        return;

    /*
     * Disable MSI.
     */
    pci_msi_disable(device);

    /*
     * Disable MSI-X.
     *
     * The map/unmap callbacks are not needed for disabling.
     */
    pci_msix_disable(
        device,
        0,
        0
    );

    /*
     * Disable legacy INTx as well.
     */
    command = pci_get_command(device);

    command |= PCI_COMMAND_INT_DISABLE;

    pci_set_command(
        device,
        command
    );

    /*
     * Software state is now definitely NONE.
     */
    pci_set_interrupt_mode(
        device,
        PCI_INTERRUPT_MODE_NONE
    );
}

bool pci_interrupt_use_legacy(
    const PCI_DEVICE *device
)
{
    uint8_t line;
    uint8_t pin;
    uint16_t command;

    if (device == 0)
        return false;

    line = pci_get_irq_line(device);
    pin = pci_get_irq_pin(device);

    /*
     * A device without an interrupt pin cannot use legacy INTx.
     */
    if (pin == 0)
        return false;

    /*
     * 0xFF means no valid IRQ line was assigned.
     */
    if (line == 0xFFu)
        return false;

    /*
     * First shut down MSI/MSI-X and mark the device as having
     * no active interrupt mode.
     */
    pci_interrupt_disable(device);

    /*
     * Enable legacy INTx.
     */
    command = pci_get_command(device);

    command &= (uint16_t)~PCI_COMMAND_INT_DISABLE;

    pci_set_command(
        device,
        command
    );

    pci_set_interrupt_mode(
        device,
        PCI_INTERRUPT_MODE_LEGACY
    );

    return true;
}

bool pci_interrupt_use_msi(
    const PCI_DEVICE *device,
    uint8_t vector,
    uint32_t message_address,
    uint32_t message_upper_address,
    uint16_t message_data
)
{
    if (device == 0)
        return false;

    /*
     * Shut down any previous interrupt mechanism first.
     */
    pci_interrupt_disable(device);

    /*
     * Enable MSI.
     *
     * pci_msi_enable() updates PCI_INTERRUPT_MODE itself.
     */
    if (!pci_msi_enable(
        device,
        vector,
        message_address,
        message_upper_address,
        message_data))
    {
        /*
         * Make failure state explicit.
         */
        pci_set_interrupt_mode(
            device,
            PCI_INTERRUPT_MODE_NONE
        );

        return false;
    }

    return true;
}

bool pci_interrupt_use_msix(
    const PCI_DEVICE *device,
    PCI_MMIO_MAP map,
    PCI_MMIO_UNMAP unmap,
    const PCI_MSI_VECTOR *vectors,
    uint16_t vector_count
)
{
    if (device == 0)
        return false;

    /*
     * Shut down any previous interrupt mechanism first.
     */
    pci_interrupt_disable(device);

    /*
     * Enable MSI-X.
     *
     * pci_msix_enable() updates PCI_INTERRUPT_MODE itself.
     */
    if (!pci_msix_enable(
        device,
        map,
        unmap,
        vectors,
        vector_count))
    {
        /*
         * Ensure software state agrees with the failed transition.
         */
        pci_set_interrupt_mode(
            device,
            PCI_INTERRUPT_MODE_NONE
        );

        return false;
    }

    return true;
}


// Interrupt state API
PCI_INTERRUPT_MODE pci_get_interrupt_mode(
    const PCI_DEVICE *device
)
{
    uint32_t i;

    if (device == 0)
        return PCI_INTERRUPT_MODE_NONE;

    for (i = 0; i < pci_device_count; ++i)
    {
        if (&pci_devices[i] == device)
            return pci_interrupt_modes[i];
    }

    return PCI_INTERRUPT_MODE_NONE;
}

bool pci_get_interrupt_info(
    const PCI_DEVICE *device,
    PCI_INTERRUPT_INFO *info
)
{
    PCI_MSI msi;
    PCI_MSIX msix;
    PCI_INTERRUPT_MODE mode;

    if (device == 0)
        return false;

    if (info == 0)
        return false;

    /*
     * Initialize the complete structure.
     */
    info->mode =
    PCI_INTERRUPT_MODE_NONE;

    info->legacy_irq =
    0xFFu;

    info->legacy_pin =
    0;

    info->vector =
    0;

    info->vector_count =
    0;

    info->message_address =
    0;

    info->message_upper_address =
    0;

    info->message_data =
    0;

    info->msix_table_size =
    0;

    info->msix_table_bar =
    0;

    info->msix_table_offset =
    0;

    info->msix_function_masked =
    false;

    mode = pci_get_interrupt_mode(device);

    info->mode = mode;

    info->legacy_irq =
    pci_get_irq_line(device);

    info->legacy_pin =
    pci_get_irq_pin(device);

    switch (mode)
    {
        case PCI_INTERRUPT_MODE_NONE:
            return true;

        case PCI_INTERRUPT_MODE_LEGACY:
            /*
             * Legacy interrupt information is already populated.
             */
            info->vector_count = 1;
            return true;

        case PCI_INTERRUPT_MODE_MSI:
        {
            if (!pci_get_msi(
                device,
                &msi))
            {
                return false;
            }

            /*
             * Current implementation only enables one MSI vector.
             */
            info->vector_count = 1;

            info->message_address =
            msi.message_address;

            info->message_upper_address =
            msi.message_upper_address;

            info->message_data =
            msi.message_data;

            return true;
        }

        case PCI_INTERRUPT_MODE_MSIX:
        {
            if (!pci_get_msix(
                device,
                &msix))
            {
                return false;
            }

            /*
             * This is the number of vectors requested by the
             * driver only if that information is stored separately.
             *
             * PCI itself only tells us the maximum table size here.
             *
             * Therefore, for now expose the MSI-X table capacity.
             */
            info->vector_count =
            msix.table_size;

            info->msix_table_size =
            msix.table_size;

            info->msix_table_bar =
            msix.table_bar;

            info->msix_table_offset =
            msix.table_offset;

            info->msix_function_masked =
            msix.function_masked;

            /*
             * The MSI-X table is not persistently mapped by the
             * current API, so we cannot safely read vector 0's
             * message address/data here.
             */
            return true;
        }

        default:
            return false;
    }
}
