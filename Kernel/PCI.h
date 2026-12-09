
// PCI.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

/*
TODO check:

Correct MSI/MSI-X bookkeeping
Your interrupt implementation has a few inconsistencies:

pci_msi_enable() rejects any vector other than zero, even though its parameter name suggests it accepts a kernel interrupt vector. Clarify the API: the actual MSI destination/vector information is programmed through the message address and message data.

pci_msi_enable() does not clear the Multiple Message Enable field when switching from a previous multiple-MSI configuration to single MSI. Explicitly set MME to zero for single-message operation.

pci_get_interrupt_info() reports one vector for MSI even when pci_msi_enable_multiple() has configured multiple messages.

For MSI-X, pci_get_interrupt_info() reports the table's capacity, not the number of vectors actually enabled by the driver.

pci_msi_disable() does not clear software interrupt bookkeeping when called independently, unlike your MSI-X disable path.

For a basic first xHCI driver, single-vector MSI or legacy interrupts may be sufficient. But make the semantics consistent before using the APIs for multiple controllers.

Also, remember that the PCI code alone cannot guarantee that an MSI address/data pair is valid. The kernel's interrupt-controller implementation must allocate and configure the destination and vector correctly.

Tighten MSI-X validation

Validate the Pending Bit Array BAR and offset as well if you intend to support complete MSI-X management.

Revisit the check requiring table_offset to be 16-byte aligned. The encoded MSI-X table offset has 8-byte alignment requirements; requiring 16-byte alignment may reject an otherwise valid table location.



*/

#ifndef PCI_H
#define PCI_H

#include <stdint.h>
#include <stdbool.h>


// PCI resource information
#define PCI_BAR_COUNT                       6

#define PCI_BAR_TYPE_MEMORY                 0
#define PCI_BAR_TYPE_IO                     1

#define PCI_BAR_MEMORY_TYPE_32              0
#define PCI_BAR_MEMORY_TYPE_64              2

#define PCI_PROGIF_UHCI                     0x00
#define PCI_PROGIF_OHCI                     0x10
#define PCI_PROGIF_EHCI                     0x20
#define PCI_PROGIF_XHCI                     0x30

#define PCI_INTERRUPT_LINE                  0x3C
#define PCI_INTERRUPT_PIN                   0x3D

#define PCI_COMMAND_IO_SPACE                0x0001
#define PCI_COMMAND_MEMORY_SPACE            0x0002
#define PCI_COMMAND_BUS_MASTER              0x0004
#define PCI_COMMAND_INT_DISABLE             0x0400

#define PCI_STATUS_CAPABILITIES             0x0010

#define PCI_CLASS_SERIAL_BUS 0x0C

#define PCI_SUBCLASS_USB 0x03

#define PCI_INTERRUPT_NONE                  0xFF

#define PCI_COMMAND_SPECIAL_CYCLES 0x0008u
#define PCI_COMMAND_MEM_WRITE_INV  0x0010u
#define PCI_COMMAND_VGA_SNOOP      0x0020u
#define PCI_COMMAND_PARITY         0x0040u
#define PCI_COMMAND_WAIT_CYCLE     0x0080u
#define PCI_COMMAND_SERR           0x0100u
#define PCI_COMMAND_FAST_BACK      0x0200u


#define PCI_CAP_PM                 0x01u
#define PCI_CAP_AGP                0x02u
#define PCI_CAP_VPD                0x03u
#define PCI_CAP_SLOT_ID            0x04u
#define PCI_CAP_MSI                0x05u
#define PCI_CAP_COMPACTPCI_HOTSWAP 0x06u
#define PCI_CAP_PCIX               0x07u
#define PCI_CAP_HYPERTRANSPORT     0x08u
#define PCI_CAP_VENDOR_SPECIFIC    0x09u
#define PCI_CAP_DEBUG_PORT         0x0Au
#define PCI_CAP_COMPACTPCI_CRC     0x0Bu
#define PCI_CAP_PCIE_HOTPLUG       0x0Cu
#define PCI_CAP_SUBSYSTEM_ID       0x0Du
#define PCI_CAP_AGP8X              0x0Eu
#define PCI_CAP_SECURE_DEVICE     0x0Fu
#define PCI_CAP_PCIE               0x10u
#define PCI_CAP_MSIX               0x11u
#define PCI_CAP_SATA               0x12u
#define PCI_CAP_ADVANCED_FEATURES 0x13u


//BEGIN PCI-side interrupt stuff
#define PCI_CAPABILITY_POINTER 0x34u

#define PCI_MSI_CONTROL_OFFSET       0x02u
#define PCI_MSI_ADDRESS_OFFSET       0x04u
#define PCI_MSI_UPPER_ADDRESS_OFFSET 0x08u
#define PCI_MSI_DATA_OFFSET_32       0x08u
#define PCI_MSI_DATA_OFFSET_64       0x0Cu
#define PCI_MSI_MASK_OFFSET_32       0x0Cu
#define PCI_MSI_MASK_OFFSET_64       0x10u
#define PCI_MSI_PENDING_OFFSET_32    0x10u
#define PCI_MSI_PENDING_OFFSET_64    0x14u

#define PCI_MSI_CONTROL_ENABLE       0x0001u

#define PCI_MSI_CONTROL_MME_MASK     0x0070u    // BUG  MSI parsing; using the same mask for both.
#define PCI_MSI_CONTROL_MME_SHIFT    4u

#define PCI_MSI_CONTROL_MMC_MASK     0x000Eu    // TODO use this instead!
#define PCI_MSI_CONTROL_MMC_SHIFT    1u

#define PCI_MSI_CONTROL_64BIT        0x0080u
#define PCI_MSI_CONTROL_MASKING      0x0100u

#define PCI_MSIX_CONTROL_OFFSET      0x02u
#define PCI_MSIX_TABLE_OFFSET        0x04u
#define PCI_MSIX_PBA_OFFSET          0x08u

#define PCI_MSIX_CONTROL_TABLE_SIZE_MASK 0x07FFu
#define PCI_MSIX_CONTROL_FUNCTION_MASK   0x4000u
#define PCI_MSIX_CONTROL_ENABLE          0x8000u

#define PCI_MSIX_TABLE_BIR_MASK       0x07u
#define PCI_MSIX_TABLE_OFFSET_MASK    0xFFFFFFF8u

#define PCI_MSIX_ENTRY_SIZE           16u
#define PCI_MSIX_ENTRY_ADDRESS        0x00u
#define PCI_MSIX_ENTRY_UPPER_ADDRESS  0x04u
#define PCI_MSIX_ENTRY_DATA           0x08u
#define PCI_MSIX_ENTRY_VECTOR_CONTROL 0x0Cu

#define PCI_MSIX_VECTOR_MASKED       0x00000001u

#define PCI_INTERRUPT_LEGACY 0u
#define PCI_INTERRUPT_MSI    1u
#define PCI_INTERRUPT_MSIX   2u

#define PCI_MSI_MAX_VECTORS  32u

#define PCI_MAX_BUSES   256


typedef enum
{
    PCI_INTERRUPT_MODE_NONE = PCI_INTERRUPT_NONE,
    PCI_INTERRUPT_MODE_LEGACY = PCI_INTERRUPT_LEGACY,
    PCI_INTERRUPT_MODE_MSI = PCI_INTERRUPT_MSI,
    PCI_INTERRUPT_MODE_MSIX = PCI_INTERRUPT_MSIX
} PCI_INTERRUPT_MODE;

typedef struct PCI_MSI_VECTOR
{
    uint32_t message_address;
    uint32_t message_upper_address;
    uint16_t message_data;
} PCI_MSI_VECTOR;


typedef struct PCI_MSI
{
    bool present;
    bool enabled;
    bool is_64bit;
    bool per_vector_masking;

    uint8_t offset;

    /*
     * PCI MSI encodes these as log2 values.
     *
     * multiple_message_capable:
     *     0 = 1 vector
     *     1 = 2 vectors
     *     2 = 4 vectors
     *     ...
     *
     * multiple_message_enable:
     *     Same encoding for the currently enabled count.
     */
    uint8_t multiple_message_capable;
    uint8_t multiple_message_enable;

    /*
     * Decoded vector counts.
     *
     * These are convenience fields and are actual counts,
     * not PCI-encoded exponents.
     */
    uint8_t multiple_message_capable_count;
    uint8_t multiple_message_enable_count;

    uint32_t message_address;
    uint32_t message_upper_address;
    uint16_t message_data;
} PCI_MSI;



typedef struct PCI_MSIX
{
    bool present;
    bool enabled;
    bool function_masked;

    uint8_t offset;

    /*
     * MSI-X Table Size field + 1.
     */
    uint16_t table_size;

    /*
     * BAR containing the MSI-X table.
     */
    uint8_t table_bar;

    /*
     * Byte offset into the BAR.
     */
    uint32_t table_offset;

    /*
     * BAR containing the Pending Bit Array.
     */
    uint8_t pba_bar;

    /*
     * Byte offset into the BAR.
     */
    uint32_t pba_offset;
} PCI_MSIX;


typedef struct PCI_INTERRUPT_INFO
{
    PCI_INTERRUPT_MODE mode;

    uint8_t legacy_irq;
    uint8_t legacy_pin;

    /*
     * For MSI this is the IRQ/vector supplied by the kernel.
     *
     * For the current single-MSI implementation this is the
     * only vector used.
     */
    uint8_t vector;

    /*
     * Number of active interrupt vectors.
     *
     * Legacy = 1
     * MSI    = 1 currently
     * MSI-X  = requested MSI-X vector count
     */
    uint16_t vector_count;

    /*
     * MSI message information.
     *
     * For MSI-X, these fields describe vector 0 when available.
     */
    uint32_t message_address;
    uint32_t message_upper_address;
    uint16_t message_data;

    /*
     * MSI-X state.
     */
    uint16_t msix_table_size;
    uint8_t msix_table_bar;
    uint32_t msix_table_offset;
    bool msix_function_masked;
} PCI_INTERRUPT_INFO;

typedef void *(*PCI_MMIO_MAP)(
    uint64_t physical_address,
    uint32_t size
);

typedef void (*PCI_MMIO_UNMAP)(
    void *virtual_address,
    uint32_t size
);
//END PCI-side interrupt stuff


typedef struct
{
    bool present;

    bool     is_io;
    bool     is_64bit;
    bool     prefetchable;

    uint64_t base;
    uint64_t size;


} PCI_BAR;

// PCI device information
typedef struct
{
    uint8_t bus;
    uint8_t device;
    uint8_t function;

    uint16_t vendor_id;
    uint16_t device_id;

    uint16_t command;
    uint16_t status;

    uint8_t revision_id;
    uint8_t prog_if;
    uint8_t subclass;
    uint8_t class_code;

    uint8_t cache_line_size;
    uint8_t latency_timer;
    uint8_t header_type;
    uint8_t bist;

    uint8_t interrupt_line;
    uint8_t interrupt_pin;

    PCI_BAR bars[PCI_BAR_COUNT];

    uint8_t primary_bus;
    uint8_t secondary_bus;
    uint8_t subordinate_bus;

    PCI_INTERRUPT_INFO interrupt;

} PCI_DEVICE;

typedef struct
{
    uint8_t offset;
    uint8_t id;
} PCI_CAPABILITY;

// typedef struct
// {
//     uint8_t bus;
//     uint8_t device;
//     uint8_t function;
//
//     uint16_t vendor_id;
//     uint16_t device_id;
//
// } PCI_RAW_DEVICE;



// PCI initialization / enumeration
void pci_init(void);

// PCI configuration-space access
uint32_t pci_read32(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset
);

uint16_t pci_read16(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset
);

uint8_t pci_read8(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset
);

// PCI presence
bool pci_device_present(
    uint8_t bus,
    uint8_t device,
    uint8_t function
);

// API declarations
bool pci_class_match(
    const PCI_DEVICE *device,
    uint8_t class_code,
    uint8_t subclass,
    uint8_t prog_if
);

bool pci_class_match_any_prog_if(
    const PCI_DEVICE *device,
    uint8_t class_code,
    uint8_t subclass
);

const PCI_DEVICE *pci_find_class(
    uint8_t class_code,
    uint8_t subclass,
    uint8_t prog_if
);

const PCI_DEVICE *pci_find_class_any_prog_if(
    uint8_t class_code,
    uint8_t subclass
);

const PCI_BAR *pci_get_bar(
    const PCI_DEVICE *device,
    uint8_t bar_index
);

bool pci_bar_is_usable(
    const PCI_BAR *bar
);

bool pci_find_capability(
    const PCI_DEVICE *device,
    uint8_t capability_id,
    uint8_t *offset
);

bool pci_get_capability(
    const PCI_DEVICE *device,
    uint8_t capability_id,
    PCI_CAPABILITY *capability
);

uint16_t pci_get_command(
    const PCI_DEVICE *device
);

void pci_set_command(
    const PCI_DEVICE *device,
    uint16_t command
);

void pci_enable_io(
    const PCI_DEVICE *device
);

void pci_disable_io(
    const PCI_DEVICE *device
);

void pci_enable_memory(
    const PCI_DEVICE *device
);

void pci_disable_memory(
    const PCI_DEVICE *device
);

void pci_enable_bus_master(
    const PCI_DEVICE *device
);

void pci_disable_bus_master(
    const PCI_DEVICE *device
);

void pci_enable_device(
    const PCI_DEVICE *device
);

void pci_disable_device(
    const PCI_DEVICE *device
);

bool pci_has_io(
    const PCI_DEVICE *device
);

bool pci_has_memory(
    const PCI_DEVICE *device
);

bool pci_has_bus_master(
    const PCI_DEVICE *device
);

uint8_t pci_get_irq_line(
    const PCI_DEVICE *device
);

uint8_t pci_get_irq_pin(
    const PCI_DEVICE *device
);

// PCI-side interrupt stuff
bool pci_get_msi(
    const PCI_DEVICE *device,
    PCI_MSI *msi
);

bool pci_get_msix(
    const PCI_DEVICE *device,
    PCI_MSIX *msix
);

bool pci_msi_supported(
    const PCI_DEVICE *device
);

bool pci_msix_supported(
    const PCI_DEVICE *device
);

uint8_t pci_msi_get_vector_count(
    const PCI_DEVICE *device
);

uint16_t pci_msix_get_table_size(
    const PCI_DEVICE *device
);

bool pci_msi_enable(
    const PCI_DEVICE *device,
    uint8_t vector,
    uint32_t message_address,
    uint32_t message_upper_address,
    uint16_t message_data
);

bool pci_msi_enable_multiple(
    const PCI_DEVICE *device,
    const PCI_MSI_VECTOR *vectors,
    uint8_t vector_count
);

void pci_msi_disable(
    const PCI_DEVICE *device
);

bool pci_msix_enable(
    const PCI_DEVICE *device,
    PCI_MMIO_MAP map,
    PCI_MMIO_UNMAP unmap,
    const PCI_MSI_VECTOR *vectors,
    uint16_t vector_count
);

void pci_msix_disable(
    const PCI_DEVICE *device,
    PCI_MMIO_MAP map,
    PCI_MMIO_UNMAP unmap
);

void pci_interrupt_disable(
    const PCI_DEVICE *device
);

bool pci_interrupt_use_legacy(
    const PCI_DEVICE *device
);

bool pci_interrupt_use_msi(
    const PCI_DEVICE *device,
    uint8_t vector,
    uint32_t message_address,
    uint32_t message_upper_address,
    uint16_t message_data
);

bool pci_interrupt_use_msix(
    const PCI_DEVICE *device,
    PCI_MMIO_MAP map,
    PCI_MMIO_UNMAP unmap,
    const PCI_MSI_VECTOR *vectors,
    uint16_t vector_count
);

PCI_INTERRUPT_MODE pci_get_interrupt_mode(
    const PCI_DEVICE *device
);

bool pci_get_interrupt_info(
    const PCI_DEVICE *device,
    PCI_INTERRUPT_INFO *info
);


// PCI database accessors.
// WARNING: The returned device pointer refers to the internal PCI database and must not be modified by the caller.
uint32_t pci_get_device_count(void);
const PCI_DEVICE *pci_get_device(uint32_t index);
const char *pci_get_class_name(uint8_t class_code);

// 🛡️ Guard
bool pci_check_guards(void);

#endif
