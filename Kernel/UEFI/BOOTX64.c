
//BEGIN ULTIMA VERSION

// BOOTX64.c        for UEFI AKA PAIN TRAIN 🥲

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "UEFI.h"
#include "BOOT_INFO.h"
#include "../include/RAM_map.h"
#include "../font.h"
#include "transition_idt.h"

CHAR16 UEFI_KERNEL_PATH[] =
{
    '\\', 'k', 'e', 'r', 'n', 'e', 'l', '.', 'b', 'i', 'n', 0
};

CHAR16 UEFI_ROM_PATH[] =
{
    '\\', 'R', 'O', 'M', '.', 'b', 'i', 'n', 0
};

CHAR16 UEFI_ROM_BACKUP_PATH[] =
{
    '\\', 'R', 'O', 'M', '.', 'b', 'i', 'n', 0
};

CHAR16 UEFI_AUDIO_PATH[] =
{
    '\\', 't', 'w', 'i', 'l', 'i', 'g', 'h', 't', '_', 'c', 'h', 'e', 's', 's', '.', 'a', 'u', 'd', 'i', 'o', '.', 'l', 'z', '4', 0
};


extern uint8_t transition_gdt[];
extern uint8_t transition_gdt_descriptor[];
extern uint8_t transition_far_pointer[];
extern uint8_t transition_protected_entry[];

extern uint8_t transition_legacy_far_pointer[];
extern uint8_t transition_legacy_entry[];

extern uint8_t transition_paging_far_pointer[];
extern uint8_t transition_paging_off[];


//BEGIN xHCI cleanup
#include <efipciio.h>

#define UEFI_XHCI_CLASS_CODE             0x0Cu
#define UEFI_XHCI_SUBCLASS               0x03u
#define UEFI_XHCI_PROG_IF                0x30u

#define UEFI_XHCI_CAP_CAPLENGTH          0x00u
#define UEFI_XHCI_CAP_HCSPARAMS1         0x04u
#define UEFI_XHCI_CAP_RTSOFF             0x18u

#define UEFI_XHCI_OP_USBCMD              0x00u
#define UEFI_XHCI_OP_USBSTS              0x04u

#define UEFI_XHCI_RUNTIME_INTR_BASE      0x20u
#define UEFI_XHCI_INTR_STRIDE            0x20u
#define UEFI_XHCI_INTR_IMAN               0x00u

#define UEFI_XHCI_USBCMD_RUN             (1u << 0)
#define UEFI_XHCI_USBCMD_HCRST           (1u << 1)
#define UEFI_XHCI_USBCMD_INTE            (1u << 2)

#define UEFI_XHCI_USBSTS_HCH             (1u << 0)
#define UEFI_XHCI_USBSTS_HCE             (1u << 12)
#define UEFI_XHCI_USBSTS_CNR             (1u << 11)

#define UEFI_XHCI_IMAN_IE                (1u << 1)

#define UEFI_XHCI_MAX_TIMEOUT            5000u

static EFI_GUID UefiPciIoProtocolGuid =
{
    0x4cf5b200,
    0x68b8,
    0x4ca5,
    { 0x9e, 0xec, 0xb2, 0x3e, 0x3f, 0x50, 0x02, 0x9a }
};

static EFI_STATUS uefi_xhci_read32(
    EFI_PCI_IO_PROTOCOL *PciIo,
    UINT32 Offset,
    UINT32 *Value
)
{
    return uefi_call_wrapper(
        PciIo->Mem.Read,
        6,
        PciIo,
        EfiPciIoWidthUint32,
        0,
        (UINT64)Offset,
        1,
        Value
    );
}


static EFI_STATUS uefi_xhci_write32(
    EFI_PCI_IO_PROTOCOL *PciIo,
    UINT32 Offset,
    UINT32 Value
)
{
    return uefi_call_wrapper(
        PciIo->Mem.Write,
        6,
        PciIo,
        EfiPciIoWidthUint32,
        0,
        (UINT64)Offset,
        1,
        &Value
    );
}

static EFI_STATUS uefi_xhci_wait_halted(
    EFI_PCI_IO_PROTOCOL *PciIo,
    UINT32 UsbStsOffset
)
{
    UINT32 i;
    UINT32 Status;

    for (i = 0; i < UEFI_XHCI_MAX_TIMEOUT; ++i)
    {
        if (EFI_ERROR(uefi_xhci_read32(
            PciIo,
            UsbStsOffset,
            &Status)))
        {
            return EFI_DEVICE_ERROR;
        }

        if ((Status & UEFI_XHCI_USBSTS_HCE) != 0)
            return EFI_DEVICE_ERROR;

        if ((Status & UEFI_XHCI_USBSTS_HCH) != 0)
            return EFI_SUCCESS;

        uefi_call_wrapper(BS->Stall, 1, 1000);
    }

    return EFI_TIMEOUT;
}


static EFI_STATUS uefi_xhci_wait_reset(
    EFI_PCI_IO_PROTOCOL *PciIo,
    UINT32 UsbcmdOffset,
    UINT32 UsbstsOffset
)
{
    UINT32 i;
    UINT32 Command;
    UINT32 Status;

    // Wait until HCRST clears.
    for (i = 0; i < UEFI_XHCI_MAX_TIMEOUT; ++i)
    {
        if (EFI_ERROR(uefi_xhci_read32(
            PciIo,
            UsbcmdOffset,
            &Command)))
        {
            return EFI_DEVICE_ERROR;
        }

        if ((Command & UEFI_XHCI_USBCMD_HCRST) == 0)
            break;

        uefi_call_wrapper(BS->Stall, 1, 1000);
    }

    if (i == UEFI_XHCI_MAX_TIMEOUT)
        return EFI_TIMEOUT;


    // Wait until Controller Not Ready clears.
    for (i = 0; i < UEFI_XHCI_MAX_TIMEOUT; ++i)
    {
        if (EFI_ERROR(uefi_xhci_read32(
            PciIo,
            UsbstsOffset,
            &Status)))
        {
            return EFI_DEVICE_ERROR;
        }

        if ((Status & UEFI_XHCI_USBSTS_CNR) == 0)
            return EFI_SUCCESS;

        uefi_call_wrapper(BS->Stall, 1, 1000);
    }

    return EFI_TIMEOUT;
}

static EFI_STATUS uefi_xhci_shutdown_controller(
    EFI_PCI_IO_PROTOCOL *PciIo,
    BOOLEAN ResetController
)
{
    EFI_STATUS Status;
    EFI_STATUS ResetStatus;

    UINT8 CapLength;

    UINT32 HcsParams1;
    UINT32 Rtsoff;

    UINT32 MaxInterrupters;
    UINT32 i;

    UINT32 UsbcmdOffset;
    UINT32 UsbstsOffset;

    UINT32 InterrupterOffset;
    UINT32 Iman;

    UINT32 Command;

    UINT64 AttributesResult;


    if (PciIo == NULL)
        return EFI_INVALID_PARAMETER;


    // Read CAPLENGTH.
    Status = uefi_call_wrapper(
        PciIo->Mem.Read,
        6,
        PciIo,
        EfiPciIoWidthUint8,
        0,
        (UINT64)UEFI_XHCI_CAP_CAPLENGTH,
        1,
        &CapLength
    );

    if (EFI_ERROR(Status))
        return Status;

    if (CapLength < 0x20u)
        return EFI_DEVICE_ERROR;


    // HCSPARAMS1.
    Status = uefi_xhci_read32(
        PciIo,
        UEFI_XHCI_CAP_HCSPARAMS1,
        &HcsParams1
    );

    if (EFI_ERROR(Status))
        return Status;


    // RTSOFF.
    Status = uefi_xhci_read32(
        PciIo,
        UEFI_XHCI_CAP_RTSOFF,
        &Rtsoff
    );

    if (EFI_ERROR(Status))
        return Status;

    Rtsoff &= ~0x1Fu;


    UsbcmdOffset = (UINT32)CapLength + UEFI_XHCI_OP_USBCMD;
    UsbstsOffset = (UINT32)CapLength + UEFI_XHCI_OP_USBSTS;


    // HCSPARAMS1.MaxIntr.
    MaxInterrupters = (HcsParams1 >> 8) & 0x7FFu;

    if (MaxInterrupters == 0)
        return EFI_DEVICE_ERROR;


    // Disable every implemented interrupter.
    for (i = 0; i < MaxInterrupters; ++i)
    {
        InterrupterOffset =
            Rtsoff +
            UEFI_XHCI_RUNTIME_INTR_BASE +
            (i * UEFI_XHCI_INTR_STRIDE);

        Status = uefi_xhci_read32(
            PciIo,
            InterrupterOffset + UEFI_XHCI_INTR_IMAN,
            &Iman
        );

        if (EFI_ERROR(Status))
            return Status;


        // IE = 0.
        // IP is RW1C; preserve its read value so a pending IP is acknowledged.
        Iman &= ~UEFI_XHCI_IMAN_IE;

        Status = uefi_xhci_write32(
            PciIo,
            InterrupterOffset + UEFI_XHCI_INTR_IMAN,
            Iman
        );

        if (EFI_ERROR(Status))
            return Status;
    }


    // Read USBCMD.
    Status = uefi_xhci_read32(
        PciIo,
        UsbcmdOffset,
        &Command
    );

    if (EFI_ERROR(Status))
        return Status;


    // Disable interrupts and stop the controller.
    Command &= ~UEFI_XHCI_USBCMD_INTE;
    Command &= ~UEFI_XHCI_USBCMD_RUN;

    Status = uefi_xhci_write32(
        PciIo,
        UsbcmdOffset,
        Command
    );

    if (EFI_ERROR(Status))
        return Status;


    // Wait for HCH = 1.
    Status = uefi_xhci_wait_halted(
        PciIo,
        UsbstsOffset
    );

    if (EFI_ERROR(Status))
        return Status;


    ResetStatus = EFI_SUCCESS;


    // Optional controller reset.
    if (ResetController)
    {
        Status = uefi_xhci_read32(
            PciIo,
            UsbcmdOffset,
            &Command
        );

        if (EFI_ERROR(Status))
            ResetStatus = Status;
        else
        {
            Command |= UEFI_XHCI_USBCMD_HCRST;

            Status = uefi_xhci_write32(
                PciIo,
                UsbcmdOffset,
                Command
            );

            if (EFI_ERROR(Status))
                ResetStatus = Status;
            else
            {
                ResetStatus = uefi_xhci_wait_reset(
                    PciIo,
                    UsbcmdOffset,
                    UsbstsOffset
                );
            }
        }
    }


    // The controller is halted. Disable PCI bus mastering so it cannot
    // initiate further DMA transactions before kernel takeover.
    Status = uefi_call_wrapper(
        PciIo->Attributes,
        4,
        PciIo,
        EfiPciIoAttributeOperationDisable,
        EFI_PCI_IO_ATTRIBUTE_BUS_MASTER,
        &AttributesResult
    );

    if (EFI_ERROR(Status))
        return Status;


    return ResetStatus;
}

static EFI_STATUS uefi_xhci_shutdown_all(
    BOOLEAN ResetController,
    UINTN *ControllerCount,
    UINTN *FailureCount
)
{
    EFI_STATUS Status;
    EFI_STATUS ControllerStatus;

    EFI_HANDLE *Handles;
    UINTN HandleCount;
    UINTN i;

    EFI_PCI_IO_PROTOCOL *PciIo;

    UINT8 ClassInfo[3];

    UINTN Found;
    UINTN Failed;


    Found = 0;
    Failed = 0;

    if (ControllerCount != NULL)
        *ControllerCount = 0;

    if (FailureCount != NULL)
        *FailureCount = 0;


    // Find every device exposing EFI_PCI_IO_PROTOCOL.
    Status = uefi_call_wrapper(
        BS->LocateHandleBuffer,
        5,
        ByProtocol,
        &UefiPciIoProtocolGuid,
        NULL,
        &HandleCount,
        &Handles
    );

    if (EFI_ERROR(Status))
        return Status;


    for (i = 0; i < HandleCount; ++i)
    {
        PciIo = NULL;

        Status = uefi_call_wrapper(
            BS->HandleProtocol,
            3,
            Handles[i],
            &UefiPciIoProtocolGuid,
            (VOID **)&PciIo
        );

        if (EFI_ERROR(Status) || PciIo == NULL)
            continue;


        // PCI configuration offsets:
        // 0x09 = Programming Interface
        // 0x0A = Subclass
        // 0x0B = Base Class
        Status = uefi_call_wrapper(
            PciIo->Pci.Read,
            5,
            PciIo,
            EfiPciIoWidthUint8,
            0x09,
            3,
            ClassInfo
        );

        if (EFI_ERROR(Status))
            continue;


        if (ClassInfo[0] != UEFI_XHCI_PROG_IF ||
            ClassInfo[1] != UEFI_XHCI_SUBCLASS ||
            ClassInfo[2] != UEFI_XHCI_CLASS_CODE)
        {
            continue;
        }


        ++Found;


        ControllerStatus = uefi_xhci_shutdown_controller(
            PciIo,
            ResetController
        );

        if (EFI_ERROR(ControllerStatus))
            ++Failed;
    }


    uefi_call_wrapper(
        BS->FreePool,
        1,
        Handles
    );


    if (ControllerCount != NULL)
        *ControllerCount = Found;

    if (FailureCount != NULL)
        *FailureCount = Failed;


    if (Failed != 0)
        return EFI_DEVICE_ERROR;

    return EFI_SUCCESS;
}
//END xHCI cleanup


// BEGIN ACPI DISCOVERY
static EFI_GUID Acpi20Guid =
{
    0x8868E871,
    0xE4F1,
    0x11D3,
    { 0xBC, 0x22, 0x00, 0x80, 0xC7, 0x3C, 0x88, 0x81 }
};

static EFI_GUID Acpi10Guid =
{
    0xEB9D2D30,
    0x2D88,
    0x11D3,
    { 0x9A, 0x16, 0x00, 0x90, 0x27, 0x3F, 0xC1, 0x4D }
};

static BOOLEAN guid_equal(const EFI_GUID *A, const EFI_GUID *B)
{
    UINTN i;

    if (A->Data1 != B->Data1)           return FALSE;
    if (A->Data2 != B->Data2)           return FALSE;
    if (A->Data3 != B->Data3)           return FALSE;

    for (i = 0; i < 8; i++)
    {
        if (A->Data4[i] != B->Data4[i]) return FALSE;
    }

    return TRUE;
}

static EFI_PHYSICAL_ADDRESS find_uefi_acpi_rsdp(EFI_SYSTEM_TABLE *SystemTable)
{
    UINTN i;
    EFI_CONFIGURATION_TABLE *Table;

    if (SystemTable == NULL)
        return 0;

    if (SystemTable->ConfigurationTable == NULL)
        return 0;

    // Prefer ACPI 2.0.
    for (i = 0; i < SystemTable->NumberOfTableEntries; i++)
    {
        Table = &SystemTable->ConfigurationTable[i];

        if (guid_equal(&Table->VendorGuid, &Acpi20Guid))
        {
            if (Table->VendorTable != NULL)
            {
                return (EFI_PHYSICAL_ADDRESS)(UINTN)Table->VendorTable;
            }
        }
    }

    // Fallback to ACPI 1.0.
    for (i = 0; i < SystemTable->NumberOfTableEntries; i++)
    {
        Table = &SystemTable->ConfigurationTable[i];

        if (guid_equal(&Table->VendorGuid, &Acpi10Guid))
        {
            if (Table->VendorTable != NULL)
            {
                return (EFI_PHYSICAL_ADDRESS)(UINTN)Table->VendorTable;
            }
        }
    }

    return 0;
}
// END ACPI DISCOVERY


//BEGIN Construct the IDTs
static void idt_set64(IDT_GATE64 *Gate, UINT64 Handler)
{
    Gate->OffsetLow = (uint16_t)Handler;
    Gate->Selector = 0x08;
    Gate->IST = 0;
    Gate->Attributes = 0x8E;
    Gate->OffsetMiddle = (uint16_t)(Handler >> 16);
    Gate->OffsetHigh = (uint32_t)(Handler >> 32);
    Gate->Reserved = 0;
}

static void idt_set32(IDT_GATE32 *Gate, UINT32 Handler)
{
    Gate->OffsetLow = (uint16_t)Handler;
    Gate->Selector = 0x10;
    Gate->Reserved = 0;
    Gate->Attributes = 0x8E;
    Gate->OffsetHigh = (uint16_t)(Handler >> 16);
}

extern uint8_t transition_idt64[];
extern uint8_t transition_idtr64[];
extern uint8_t transition_idt32[];
extern uint8_t transition_idtr32[];
extern uint32_t transition_exception_stub_offsets64[];
extern uint32_t transition_exception_stub_offsets32[];
extern uint32_t transition_exception_vector[];
extern uint32_t transition_exception_error[];

typedef struct __attribute__((packed))
{
    UINT64 Vector;
    UINT64 ErrorCode;

    UINT64 EIP;
    UINT64 CS;
    UINT64 EFLAGS;

    UINT64 CR2;

} EXCEPTION_STATE;

_Static_assert(sizeof(EXCEPTION_STATE) == 48, "EXCEPTION_STATE size mismatch");

extern UINT8 transition_exception_callback[];
extern uint8_t transition_exception_state[];

static void __attribute__((ms_abi)) exception_handler(const EXCEPTION_STATE *State);

//END Construct the IDTs


static void prepare_transition_idts(EFI_PHYSICAL_ADDRESS Base)
{
    IDT_GATE64 *Idt64;
    IDT_GATE32 *Idt32;
    IDTR64 *Idtr64;
    IDTR32 *Idtr32;

    UINTN i;
    UINT64 Handler;

    Idt64 = (IDT_GATE64 *)(UINTN)(Base + (transition_idt64 - transition_blob_start));
    Idt32 = (IDT_GATE32 *)(UINTN)(Base + (transition_idt32 - transition_blob_start));
    Idtr64 = (IDTR64 *)(UINTN)(Base + (transition_idtr64 - transition_blob_start));
    Idtr32 = (IDTR32 *)(UINTN)(Base + (transition_idtr32 - transition_blob_start));

    for (i = 0; i < TRANSITION_IDT_ENTRIES; i++)
    {
        Handler = Base + transition_exception_stub_offsets64[i];
        idt_set64(&Idt64[i], Handler);

        Handler = Base + transition_exception_stub_offsets32[i];
        idt_set32(&Idt32[i], (UINT32)Handler);
    }

    Idtr64->Limit = sizeof(IDT_GATE64) * TRANSITION_IDT_ENTRIES - 1;
    Idtr64->Base = (UINT64)(UINTN)Idt64;

    Idtr32->Limit = sizeof(IDT_GATE32) * TRANSITION_IDT_ENTRIES - 1;
    Idtr32->Base = (UINT32)(UINTN)Idt32;
}

static EFI_STATUS prepare_transition(EFI_PHYSICAL_ADDRESS *TrampolineAddress)
{
    EFI_STATUS Status;
    UINTN Size;
    UINTN Pages = 1;
    EFI_PHYSICAL_ADDRESS Address = UEFI_TRAMPOLINE_ADDRESS;
    UINT64 GdtAddress;
    UINT64 EntryAddress;
    UINT64 PagingOffAddress;
    UINT64 LegacyAddress;
    UINT8 *Destination;
    UINT8 *Source;
    UINT8 *GdtDescriptor;
    UINT8 *FarPointer;
    UINT8 *PagingFarPointer;
    UINT8 *LegacyFarPointer;
    UINTN i;

    if (TrampolineAddress == NULL)
        return EFI_INVALID_PARAMETER;

    *TrampolineAddress = 0;

    Size = (UINTN)(transition_blob_end - transition_blob_start);

    if (Size == 0 || Size > UEFI_PAGE_SIZE)
        return EFI_BAD_BUFFER_SIZE;

    Status = uefi_call_wrapper(
        BS->AllocatePages,
        4,
        AllocateAddress,
        EfiLoaderCode,
        Pages,
        &Address);

    if (EFI_ERROR(Status))
        return Status;

    if (Address != UEFI_TRAMPOLINE_ADDRESS ||
        Address > UINT32_MAX ||
        Size > 0x100000000ULL - Address)
    {
        uefi_call_wrapper(BS->FreePages, 2, Address, Pages);
        return EFI_UNSUPPORTED;
    }

    *TrampolineAddress = Address;

    Destination = (UINT8 *)(UINTN)Address;
    Source = transition_blob_start;

    for (i = 0; i < Size; i++)
        Destination[i] = Source[i];

    GdtAddress = Address + (UINTN)(transition_gdt - transition_blob_start);
    EntryAddress = Address + (UINTN)(transition_protected_entry - transition_blob_start);
    PagingOffAddress = Address + (UINTN)(transition_paging_off - transition_blob_start);
    LegacyAddress = Address + (UINTN)(transition_legacy_entry - transition_blob_start);

    GdtDescriptor = Destination + (UINTN)(transition_gdt_descriptor - transition_blob_start);
    FarPointer = Destination + (UINTN)(transition_far_pointer - transition_blob_start);
    PagingFarPointer = Destination + (UINTN)(transition_paging_far_pointer - transition_blob_start);
    LegacyFarPointer = Destination + (UINTN)(transition_legacy_far_pointer - transition_blob_start);

    if (GdtAddress > UINT32_MAX ||
        EntryAddress > UINT32_MAX ||
        PagingOffAddress > UINT32_MAX ||
        LegacyAddress > UINT32_MAX)
    {
        uefi_call_wrapper(BS->FreePages, 2, Address, Pages);
        *TrampolineAddress = 0;
        return EFI_UNSUPPORTED;
    }

    *(UINT16 *)GdtDescriptor = 31;
    *(UINT64 *)(GdtDescriptor + 2) = GdtAddress;

    *(UINT64 *)FarPointer = EntryAddress;
    *(UINT16 *)(FarPointer + 8) = 0x10;

    *(UINT32 *)PagingFarPointer = (UINT32)PagingOffAddress;
    *(UINT16 *)(PagingFarPointer + 4) = 0x10;

    *(UINT32 *)LegacyFarPointer = (UINT32)LegacyAddress;
    *(UINT16 *)(LegacyFarPointer + 4) = 0x10;

    prepare_transition_idts(Address);

    *(UINT64 *)(Destination +
        (UINTN)(transition_exception_callback - transition_blob_start)) =
        (UINT64)(UINTN)exception_handler;

    return EFI_SUCCESS;
}


static EFI_GRAPHICS_OUTPUT_PROTOCOL GopCopy;
static EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE GopModeCopy;
static EFI_GRAPHICS_OUTPUT_MODE_INFORMATION GopInfoCopy;

static BOOLEAN DebugGopAvailable = FALSE;


static EFI_STATUS allocate_boot_info(BOOT_INFO **BootInfo, EFI_PHYSICAL_ADDRESS *BootInfoAddress)
{
    EFI_STATUS Status;
    EFI_PHYSICAL_ADDRESS Address = UEFI_BOOT_INFO_ADDRESS;

    if (BootInfo == NULL || BootInfoAddress == NULL)
        return EFI_INVALID_PARAMETER;

    *BootInfo = NULL;
    *BootInfoAddress = 0;

    Status = uefi_call_wrapper(
        BS->AllocatePages,
        4,
        AllocateAddress,
        EfiLoaderData,
        1,
        &Address);

    if (EFI_ERROR(Status))
        return Status;

    if (Address != UEFI_BOOT_INFO_ADDRESS ||
        Address > UINT32_MAX)
    {
        uefi_call_wrapper(BS->FreePages, 2, Address, 1);
        return EFI_UNSUPPORTED;
    }

    *BootInfoAddress = Address;
    *BootInfo = (BOOT_INFO *)(UINTN)Address;

    SetMem(*BootInfo, sizeof(BOOT_INFO), 0);

    (*BootInfo)->version = BOOT_INFO_VERSION;
    (*BootInfo)->size = sizeof(BOOT_INFO);
    (*BootInfo)->boot_source = BOOT_SOURCE_UEFI;

    return EFI_SUCCESS;
}

//BEGIN GOP
// chooses the smallest available 4:3 GOP mode that can accommodate 320×240 source. NOTE: 1000 FPS (Console) at 9% CPU (AMD Ryzen9 5900X) load. OK, GOP is not so bad after all...
static EFI_STATUS select_gop_mode(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop)
{
    EFI_STATUS Status;
    UINT32 Mode;
    UINT32 BestMode = 0;

    UINT64 BestArea = GOP_MAX_PIXEL_AREA;
    BOOLEAN Found = FALSE;

    UINTN InfoSize;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info;

    if (Gop == NULL || Gop->Mode == NULL)
        return EFI_UNSUPPORTED;

    for (Mode = 0; Mode < Gop->Mode->MaxMode; ++Mode)
    {
        Info = NULL;
        InfoSize = 0;

        Status = uefi_call_wrapper(Gop->QueryMode, 4, Gop, Mode, &InfoSize, &Info);

        if (EFI_ERROR(Status) || Info == NULL)
            continue;

        UINT64 W = Info->HorizontalResolution;
        UINT64 H = Info->VerticalResolution;

        UINT64 Area = W * H;

        // ye,... GOP 💩 does not support 320x240 -.- 😤
        if (W >= 320 && H >= 240 && W * 3 == H * 4 && Area <= GOP_MAX_PIXEL_AREA && (!Found || Area < BestArea))
        {
            BestArea = Area;
            BestMode = Mode;
            Found = TRUE;
        }

        uefi_call_wrapper(BS->FreePool, 1, Info);
    }

    if (!Found)
        return EFI_UNSUPPORTED;

    return uefi_call_wrapper(Gop->SetMode, 2, Gop, BestMode);
}

static EFI_STATUS discover_framebuffer(BOOT_INFO *BootInfo)
{
    EFI_STATUS Status;
    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop = NULL;

    EFI_PHYSICAL_ADDRESS Base;
    UINT64 Size;
    UINT64 MaxExclusive;

    MaxExclusive = GOP_MAX_PHYSICAL_ADDRESS + 1ULL;

    Status = uefi_call_wrapper(BS->LocateProtocol, 3, &GraphicsOutputProtocol, NULL, (VOID **)&Gop);

    if (EFI_ERROR(Status))
        return Status;

    if (Gop == NULL || Gop->Mode == NULL || Gop->Mode->Info == NULL)
        return EFI_UNSUPPORTED;

    Base = Gop->Mode->FrameBufferBase;
    Size = Gop->Mode->FrameBufferSize;

    if (Base == 0 || Size == 0)
        return EFI_UNSUPPORTED;

    // Validate the complete framebuffer range.
    if (Base >= MaxExclusive || Size > MaxExclusive - Base)
        return EFI_UNSUPPORTED;

    if (Gop->Mode->Info->PixelFormat != PixelRedGreenBlueReserved8BitPerColor && Gop->Mode->Info->PixelFormat != PixelBlueGreenRedReserved8BitPerColor)
        return EFI_UNSUPPORTED;

    BootInfo->framebuffer_address = Base;
    BootInfo->framebuffer_size = Size;

    BootInfo->framebuffer_width = Gop->Mode->Info->HorizontalResolution;
    BootInfo->framebuffer_height = Gop->Mode->Info->VerticalResolution;
    BootInfo->framebuffer_pitch = Gop->Mode->Info->PixelsPerScanLine;
    BootInfo->framebuffer_format = (uint32_t)Gop->Mode->Info->PixelFormat;

    BootInfo->flags |= BOOT_FLAG_GOP_AVAILABLE;

    return EFI_SUCCESS;
}
//END GOP

//BEGIN DE-BUG
typedef struct
{
    UINT64 CR0;
    UINT64 CR3;
    UINT64 CR4;
    UINT64 EFER;
    UINT64 RFLAGS;

    UINT64 TrampolinePhysical;
    UINT64 TrampolineRuntime;

    UINT64 CR0BeforePagingOff;

    UINT64 KernelAddress;
    UINT64 StackTop;
    UINT64 BootInfoAddress;

} CPU_STATE;

static void debug_read_cpu_state(   //TODO remove?
CPU_STATE *State,
UINT64 TrampolinePhysical,
UINT64 TrampolineRuntime,
UINT64 KernelAddress,
UINT64 StackTop,
UINT64 BootInfoAddress)
{
    UINT32 EAX;
    UINT32 EDX;

    // CR0

    __asm__ volatile (
        "mov %%cr0, %0"
        : "=r"(State->CR0)
    );

    // CR3

    __asm__ volatile (
        "mov %%cr3, %0"
        : "=r"(State->CR3)
    );

    // CR4

    __asm__ volatile (
        "mov %%cr4, %0"
        : "=r"(State->CR4)
    );

    // EFER

    __asm__ volatile (
        "rdmsr"
        : "=a"(EAX), "=d"(EDX)
        : "c"(0xC0000080)
    );

    State->EFER = ((UINT64)EDX << 32) | EAX;

    // RFLAGS

    __asm__ volatile (
        "pushfq\n\t"
        "popq %0\n\t"
        : "=r"(State->RFLAGS)
        :
        : "memory"
    );

    // Trampoline addresses

    State->TrampolinePhysical = TrampolinePhysical;
    State->TrampolineRuntime = TrampolineRuntime;

    State->KernelAddress = KernelAddress;
    State->StackTop = StackTop;
    State->BootInfoAddress = BootInfoAddress;

    // Initial CR0 snapshot.
    // Updated again immediately before entering the trampoline.

    State->CR0BeforePagingOff = State->CR0;
}
//END DE-BUG

static void debug_draw_cpu_state(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, const CPU_STATE *State);
static void debug_update_cr0(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINT64 CR0);
static VOID debug_print_memory_map(EFI_MEMORY_DESCRIPTOR *MemoryMap, UINTN MemoryMapSize, UINTN DescriptorSize);

static EFI_STATUS exit_boot_services(EFI_HANDLE ImageHandle, BOOT_INFO *BootInfo)
{
    EFI_STATUS Status;

    EFI_MEMORY_DESCRIPTOR *MemoryMap = NULL;

    UINTN MapSize = UEFI_MEMORY_MAP_SIZE;
    UINTN MapKey = 0;

    UINTN DescriptorSize = 0;
    UINT32 DescriptorVersion = 0;

    UINTN Pages;
    UINTN Attempt;

    UINTN RequiredSize;
    UINTN DescriptorCount;
    UINTN OldPages;

    UINTN MaxUINTN = ~(UINTN)0;

    //BEGIN xHCI cleanup
    UINTN XhciCount;
    UINTN XhciFailures;
    // Stop all xHCI controllers before collecting the final memory map.
    Status = uefi_xhci_shutdown_all(
        TRUE,       // ResetController
        &XhciCount,
        &XhciFailures
    );
    //END xHCI cleanup

    EFI_PHYSICAL_ADDRESS MapAddress = UEFI_MAX_PHYSICAL_ADDRESS;

    // VALIDATE INPUT
    if (BootInfo == NULL || MapSize == 0)
        return EFI_INVALID_PARAMETER;

    // INITIAL PAGE CALCULATION
    Pages = MapSize / UEFI_PAGE_SIZE;

    if (MapSize % UEFI_PAGE_SIZE != 0)
        Pages++;

    if (Pages == 0 ||
        Pages > MaxUINTN / UEFI_PAGE_SIZE)
        return EFI_BAD_BUFFER_SIZE;

    // ALLOCATE INITIAL MEMORY-MAP BUFFER
    Status = uefi_call_wrapper(
        BS->AllocatePages,
        4,
        AllocateMaxAddress,
        EfiLoaderData,
        Pages,
        &MapAddress);

    if (EFI_ERROR(Status))
        return Status;

    MemoryMap = (EFI_MEMORY_DESCRIPTOR *)(UINTN)MapAddress;

    // EXIT BOOT SERVICES RETRY LOOP
    for (Attempt = 0; Attempt < 5; Attempt++)
    {
        // Safe because Pages was validated.
        MapSize = Pages * UEFI_PAGE_SIZE;

        // GET MEMORY MAP
        Status = uefi_call_wrapper(
            BS->GetMemoryMap,
            5,
            &MapSize,
            MemoryMap,
            &MapKey,
            &DescriptorSize,
            &DescriptorVersion);

        // WARNING:
        // NO ALLOCATIONS
        // NO FREEING
        // NO PRINTING
        // NO UNNECESSARY BOOT SERVICES

        // MEMORY MAP BUFFER TOO SMALL
        if (Status == EFI_BUFFER_TOO_SMALL)
        {
            OldPages = Pages;

            if (DescriptorSize == 0)
                return EFI_DEVICE_ERROR;

            // Check: MapSize + 2 * DescriptorSize

            if (DescriptorSize > MaxUINTN / 2)
                return EFI_BAD_BUFFER_SIZE;

            if (MapSize > MaxUINTN - (2 * DescriptorSize))
                return EFI_BAD_BUFFER_SIZE;

            RequiredSize = MapSize + (2 * DescriptorSize);

            if (RequiredSize == 0)
                return EFI_BAD_BUFFER_SIZE;

            // CALCULATE REQUIRED PAGE COUNT
            Pages = RequiredSize / UEFI_PAGE_SIZE;

            if (RequiredSize % UEFI_PAGE_SIZE != 0)
                Pages++;

            if (Pages == 0 ||
                Pages > MaxUINTN / UEFI_PAGE_SIZE)
                return EFI_BAD_BUFFER_SIZE;

            // FREE OLD BUFFER
            Status = uefi_call_wrapper(
                BS->FreePages,
                2,
                MapAddress,
                OldPages);

            if (EFI_ERROR(Status))
                return Status;

            MapAddress = UEFI_MAX_PHYSICAL_ADDRESS;

            // ALLOCATE NEW BUFFER
            Status = uefi_call_wrapper(
                BS->AllocatePages,
                4,
                AllocateMaxAddress,
                EfiLoaderData,
                Pages,
                &MapAddress);

            if (EFI_ERROR(Status))
                return Status;

            MemoryMap = (EFI_MEMORY_DESCRIPTOR *)(UINTN)MapAddress;

            // Obtain a completely fresh memory map and MapKey.
            continue;
        }

        // HANDLE OTHER ERRORS
        if (EFI_ERROR(Status))
            return Status;

        // VALIDATE SUCCESSFUL MEMORY MAP
        if (DescriptorSize == 0 ||
            MapSize == 0 ||
            MapSize % DescriptorSize != 0 ||
            DescriptorSize > UINT32_MAX)
        {
            return EFI_DEVICE_ERROR;
        }

        DescriptorCount = MapSize / DescriptorSize;

        if (DescriptorCount > UINT32_MAX)
            return EFI_BAD_BUFFER_SIZE;

        // POPULATE BOOT_INFO
        BootInfo->memory_map_count = (uint32_t)DescriptorCount;
        BootInfo->memory_map_address = (uint64_t)(UINTN)MemoryMap;
        BootInfo->memory_map_size = (uint64_t)MapSize;
        BootInfo->memory_descriptor_size = (uint32_t)DescriptorSize;
        BootInfo->memory_descriptor_version = DescriptorVersion;

        // EXIT BOOT SERVICES
        Status = uefi_call_wrapper(
            BS->ExitBootServices,
            2,
            ImageHandle,
            MapKey);

        if (!EFI_ERROR(Status))
        {
            // MemoryMap and BootInfo must remain allocated.
            // Boot Services are no longer available.

            return EFI_SUCCESS;
        }

        // MEMORY MAP CHANGED
        if (Status != EFI_INVALID_PARAMETER)
            return Status;

        // Retry GetMemoryMap() with the existing buffer.
        // Do not allocate, free, or print here.
    }

    return EFI_ABORTED;
}

//BEGIN fixed-address allocator
static EFI_STATUS load_kernel(EFI_HANDLE ImageHandle, EFI_PHYSICAL_ADDRESS *KernelAddress, UINTN *KernelSize)
{
    EFI_STATUS Status;
    EFI_LOADED_IMAGE *LoadedImage = NULL;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *FileSystem = NULL;
    EFI_FILE_HANDLE Root = NULL;
    EFI_FILE_HANDLE File = NULL;
    EFI_FILE_INFO *FileInfo = NULL;
    UINTN InfoSize = 0;
    UINTN ReadSize;
    UINTN Pages;
    UINT8 *Destination;

    Status = uefi_call_wrapper(
    BS->HandleProtocol,
    3,
    ImageHandle,
    &LoadedImageProtocol,
    (VOID **)&LoadedImage);

    if (EFI_ERROR(Status))
        return Status;

    Status = uefi_call_wrapper(
        BS->HandleProtocol,
        3,
        LoadedImage->DeviceHandle,
        &FileSystemProtocol,
        (VOID **)&FileSystem);

    if (EFI_ERROR(Status))
        return Status;

    Status = uefi_call_wrapper(
        FileSystem->OpenVolume,
        2,
        FileSystem,
        &Root);

    if (EFI_ERROR(Status))
        return Status;

    Status = uefi_call_wrapper(
        Root->Open,
        5,
        Root,
        &File,
        UEFI_KERNEL_PATH,
        EFI_FILE_MODE_READ,
        0);

    if (EFI_ERROR(Status))
        return Status;

    Status = uefi_call_wrapper(
        File->GetInfo,
        4,
        File,
        &gEfiFileInfoGuid,
        &InfoSize,
        NULL);

    if (Status != EFI_BUFFER_TOO_SMALL)
        return EFI_LOAD_ERROR;

    Status = uefi_call_wrapper(
        BS->AllocatePool,
        3,
        EfiLoaderData,
        InfoSize,
        (VOID **)&FileInfo);

    if (EFI_ERROR(Status))
        return Status;

    Status = uefi_call_wrapper(
        File->GetInfo,
        4,
        File,
        &gEfiFileInfoGuid,
        &InfoSize,
        FileInfo);

    if (EFI_ERROR(Status))
        return Status;

    if (FileInfo->FileSize == 0 || FileInfo->FileSize > RAM_KERNEL_MAX_END - RAM_KERNEL_LOAD)
    {
        uefi_call_wrapper(BS->FreePool, 1, FileInfo);
        return EFI_BAD_BUFFER_SIZE;
    }

    *KernelSize = (UINTN)FileInfo->FileSize;

    uefi_call_wrapper(
        BS->FreePool,
        1,
        FileInfo);

    if (*KernelSize == 0 ||
        *KernelSize > (RAM_KERNEL_MAX_END - RAM_KERNEL_LOAD))
        return EFI_BAD_BUFFER_SIZE;

    // This reserves the entire 3 MiB region even if kernel is smaller. Its fine.
    Pages = (RAM_KERNEL_MAX_END - RAM_KERNEL_LOAD) / UEFI_PAGE_SIZE;

    *KernelAddress = RAM_KERNEL_LOAD;

    Status = uefi_call_wrapper(
        BS->AllocatePages,
        4,
        AllocateAddress,
        EfiLoaderData,
        Pages,
        KernelAddress);

    if (EFI_ERROR(Status))
        return Status;

    Destination = (UINT8 *)(UINTN)(*KernelAddress);
    ReadSize = *KernelSize;

    Status = uefi_call_wrapper(
        File->Read,
        3,
        File,
        &ReadSize,
        Destination);

    if (EFI_ERROR(Status))
        return Status;

    if (ReadSize != *KernelSize)
        return EFI_DEVICE_ERROR;

    uefi_call_wrapper(File->Close, 1, File);
    uefi_call_wrapper(Root->Close, 1, Root);

    return EFI_SUCCESS;
}

static EFI_STATUS reserve_kernel_stack(void)
{
    EFI_PHYSICAL_ADDRESS Address = RAM_STACK_BOTTOM;
    UINTN Pages = (RAM_STACK_TOP - RAM_STACK_BOTTOM) / UEFI_PAGE_SIZE;

    return uefi_call_wrapper(
        BS->AllocatePages,
        4,
        AllocateAddress,
        EfiLoaderData,
        Pages,
        &Address);
}
//END fixed-address allocator

//BEGIN temporary transition stack
static EFI_STATUS allocate_transition_stack(
    EFI_PHYSICAL_ADDRESS *StackAddress,
    EFI_PHYSICAL_ADDRESS *StackTop)
{
    EFI_STATUS Status;

    EFI_PHYSICAL_ADDRESS Address = UEFI_MAX_PHYSICAL_ADDRESS;

    if (StackAddress == NULL || StackTop == NULL)
        return EFI_INVALID_PARAMETER;

    *StackAddress = 0;
    *StackTop = 0;

    Status = uefi_call_wrapper(
        BS->AllocatePages,
        4,
        AllocateMaxAddress,
        EfiLoaderData,
        1,
        &Address);

    if (EFI_ERROR(Status))
        return Status;

    // Validate the complete page is below 4 GiB.
    if (Address == 0 ||
        Address > UINT32_MAX ||
        Address > 0x100000000ULL - UEFI_PAGE_SIZE)
    {
        uefi_call_wrapper(
            BS->FreePages,
            2,
            Address,
            1);

        return EFI_UNSUPPORTED;
    }

    // Keep the stack pointer inside the allocated page.
    // Leave 16 bytes at the top.
    *StackAddress = Address;
    *StackTop = Address + UEFI_PAGE_SIZE - 16;

    return EFI_SUCCESS;
}
//END temporary transition stack

//BEGIN let UEFI allocate stuff dynamically
static EFI_STATUS allocate_kernel_region(UINT64 Size, EFI_PHYSICAL_ADDRESS *Address)
{
    UINTN Pages;

    if (Size == 0 || Size > UINT64_MAX - (UEFI_PAGE_SIZE - 1))
        return EFI_INVALID_PARAMETER;

    Pages = (UINTN)((Size + UEFI_PAGE_SIZE - 1) / UEFI_PAGE_SIZE);

    *Address = UEFI_MAX_PHYSICAL_ADDRESS;

    return uefi_call_wrapper(
        BS->AllocatePages,
        4,
        AllocateMaxAddress,
        EfiLoaderData,
        Pages,
        Address);
}
//END let UEFI allocate stuff dynamically

//BEGIN generic file loader
static EFI_STATUS load_blob(
    EFI_FILE_HANDLE Root,
    CHAR16 *Path,
    UINT64 MaximumSize,
    UINT64 ReserveSize,
    EFI_PHYSICAL_ADDRESS *Address,
    UINT64 *LoadedSize,
    BOOLEAN Required)
{
    EFI_STATUS Status;
    EFI_FILE_HANDLE File = NULL;
    EFI_FILE_INFO *FileInfo = NULL;

    UINTN InfoSize = 0;
    UINTN ReadSize;
    UINTN Pages;

    EFI_PHYSICAL_ADDRESS PhysicalAddress = UEFI_MAX_PHYSICAL_ADDRESS;

    if (Root == NULL || Path == NULL || Address == NULL || LoadedSize == NULL || MaximumSize == 0)
    {
        return EFI_INVALID_PARAMETER;
    }

    *Address = 0;
    *LoadedSize = 0;

    // Open file.
    Status = uefi_call_wrapper(
        Root->Open,
        5,
        Root,
        &File,
        Path,
        EFI_FILE_MODE_READ,
        0);

    if (EFI_ERROR(Status))
    {
        return Required ? Status : EFI_SUCCESS;
    }

    // Retrieve file information size.
    Status = uefi_call_wrapper(
        File->GetInfo,
        4,
        File,
        &gEfiFileInfoGuid,
        &InfoSize,
        NULL);

    if (Status != EFI_BUFFER_TOO_SMALL)
    {
        Status = EFI_LOAD_ERROR;
        goto cleanup;
    }

    // Allocate information buffer.
    Status = uefi_call_wrapper(
        BS->AllocatePool,
        3,
        EfiLoaderData,
        InfoSize,
        (VOID **)&FileInfo);

    if (EFI_ERROR(Status))
        goto cleanup;

    // Retrieve file information.
    Status = uefi_call_wrapper(
        File->GetInfo,
        4,
        File,
        &gEfiFileInfoGuid,
        &InfoSize,
        FileInfo);

    if (EFI_ERROR(Status))
        goto cleanup;

    // Validate file size.
    if (FileInfo->FileSize == 0 || FileInfo->FileSize > MaximumSize || FileInfo->FileSize > (uint64_t)(~(UINTN)0))
    {
        Status = EFI_BAD_BUFFER_SIZE;
        goto cleanup;
    }

    // Calculate allocation size.
    if (ReserveSize == 0)
        ReserveSize = FileInfo->FileSize;

    if (ReserveSize < FileInfo->FileSize || ReserveSize > UINT64_MAX - (UEFI_PAGE_SIZE - 1))
    {
        Status = EFI_BAD_BUFFER_SIZE;
        goto cleanup;
    }

    Pages = (UINTN)((ReserveSize + UEFI_PAGE_SIZE - 1) / UEFI_PAGE_SIZE);


    if (Pages == 0)
    {
        Status = EFI_BAD_BUFFER_SIZE;
        goto cleanup;
    }

    // Allocate physical memory below 4 GiB.
    Status = uefi_call_wrapper(
        BS->AllocatePages,
        4,
        AllocateMaxAddress,
        EfiLoaderData,
        Pages,
        &PhysicalAddress);

    if (EFI_ERROR(Status))
        goto cleanup;


    if (PhysicalAddress > UEFI_MAX_PHYSICAL_ADDRESS || Pages > (0x100000000ULL - PhysicalAddress) / UEFI_PAGE_SIZE)
    {
        uefi_call_wrapper(
            BS->FreePages,
            2,
            PhysicalAddress,
            Pages);

        PhysicalAddress = 0;

        Status = EFI_UNSUPPORTED;
        goto cleanup;
    }

    // Read file into allocated physical memory.
    ReadSize = (UINTN)FileInfo->FileSize;

    Status = uefi_call_wrapper(
        File->Read,
        3,
        File,
        &ReadSize,
        (VOID *)(UINTN)PhysicalAddress);

    if (EFI_ERROR(Status) || ReadSize != FileInfo->FileSize)
    {
        if (!EFI_ERROR(Status))
            Status = EFI_DEVICE_ERROR;

        uefi_call_wrapper(
            BS->FreePages,
            2,
            PhysicalAddress,
            Pages);

        PhysicalAddress = 0;
        goto cleanup;
    }

    // Success.
    *Address = PhysicalAddress;
    *LoadedSize = ReadSize;

    Status = EFI_SUCCESS;

    cleanup:

    if (FileInfo != NULL)
    {
        uefi_call_wrapper(
            BS->FreePool,
            1,
            FileInfo);
    }

    if (File != NULL)
    {
        uefi_call_wrapper(
            File->Close,
            1,
            File);
    }

    return Status;
}
//END generic file loader

static EFI_STATUS reserve_kernel_memory(EFI_HANDLE ImageHandle, BOOT_INFO *BootInfo)
{
    EFI_STATUS Status;

    EFI_LOADED_IMAGE *LoadedImage = NULL;

    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *FileSystem = NULL;

    EFI_FILE_HANDLE Root = NULL;

    if (BootInfo == NULL)
        return EFI_INVALID_PARAMETER;

    // Obtain loaded image.
    Status = uefi_call_wrapper(
        BS->HandleProtocol,
        3,
        ImageHandle,
        &LoadedImageProtocol,
        (VOID **)&LoadedImage);

    if (EFI_ERROR(Status))
        return Status;

    // Obtain filesystem.
    Status = uefi_call_wrapper(
        BS->HandleProtocol,
        3,
        LoadedImage->DeviceHandle,
        &FileSystemProtocol,
        (VOID **)&FileSystem);

    if (EFI_ERROR(Status))
        return Status;

    // Open filesystem root.
    Status = uefi_call_wrapper(
        FileSystem->OpenVolume,
        2,
        FileSystem,
        &Root);

    if (EFI_ERROR(Status))
        return Status;

    //NOTE: "just" reserve Memory for ROM & Backup
    Status = allocate_kernel_region(
        RAM_ROM_MAX_SIZE,
        &BootInfo->rom_address);

    if (EFI_ERROR(Status))
        goto cleanup;

    Status = allocate_kernel_region(
        RAM_ROM_BACKUP_SIZE,
        &BootInfo->rom_backup_address);

    if (EFI_ERROR(Status))
        goto cleanup;

    // DMA
    Status = allocate_kernel_region(
        RAM_DMA_SIZE,
        &BootInfo->dma_address);

    if (EFI_ERROR(Status))
        goto cleanup;

    // POOL
    Status = allocate_kernel_region(
        RAM_POOL_SIZE,
        &BootInfo->pool_address);

    if (EFI_ERROR(Status))
        goto cleanup;

    // HEAP
    Status = allocate_kernel_region(
        RAM_HEAP_SIZE,
        &BootInfo->heap_address);

    if (EFI_ERROR(Status))
        goto cleanup;

    // AUDIO, WARNING this is a COMPRESSED file!
    Status = allocate_kernel_region(
        RAM_AUDIO_MAX_SIZE,
        &BootInfo->audio_address);

    if (EFI_ERROR(Status))
        goto cleanup;

    BootInfo->audio_size = RAM_AUDIO_MAX_SIZE;

    // Status = load_blob(
    //     Root, UEFI_AUDIO_PATH,
    //     AUDIO_BLOB_SIZE, AUDIO_BLOB_SIZE,
    //     &BootInfo->audio_address,
    //     &BootInfo->audio_size, TRUE);
    //
    // if (EFI_ERROR(Status))
    //     goto cleanup;

    Status = EFI_SUCCESS;

cleanup:

    if (Root != NULL)
    {
        uefi_call_wrapper(
            Root->Close,
            1,
            Root);
    }

    return Status;
}

static void splash_draw( EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop );
static void debug_draw_exception(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, const EXCEPTION_STATE *State);
static void debug_uefi_checkpoint(EFI_PHYSICAL_ADDRESS KernelAddress, EFI_PHYSICAL_ADDRESS TrampolineAddress, EFI_PHYSICAL_ADDRESS StackTop, EFI_PHYSICAL_ADDRESS BootInfoAddress);

EFI_STATUS EFIAPI efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
    EFI_STATUS Status;
    EFI_PHYSICAL_ADDRESS KernelAddress = 0;
    EFI_PHYSICAL_ADDRESS TrampolineAddress = 0;
    EFI_PHYSICAL_ADDRESS BootInfoAddress = 0;
    UINTN KernelSize = 0;
    BOOT_INFO *BootInfo = NULL;
    TRANSITION_FUNC Transition;

    EFI_PHYSICAL_ADDRESS TransitionStackAddress = 0;
    EFI_PHYSICAL_ADDRESS TransitionStackTop = 0;

    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop = NULL;

    CPU_STATE CpuState;

    InitializeLib(ImageHandle, SystemTable);

    //BEGIN GOP
    Status = uefi_call_wrapper(
        BS->LocateProtocol,
        3,
        &GraphicsOutputProtocol,
        NULL,
        (VOID **)&Gop);

    if (!EFI_ERROR(Status) && Gop != NULL && Gop->Mode != NULL && Gop->Mode->Info != NULL)
    {
        EFI_STATUS ModeStatus;

        ModeStatus = select_gop_mode(Gop);

        // Keep firmware's original mode if selection fails.
        if (EFI_ERROR(ModeStatus))
        {
            // Nothing to do. 💩
        }

        GopCopy = *Gop;
        GopModeCopy = *Gop->Mode;
        GopInfoCopy = *Gop->Mode->Info;

        GopModeCopy.Info = &GopInfoCopy;
        GopCopy.Mode = &GopModeCopy;

        DebugGopAvailable = TRUE;

        splash_draw(Gop);
        // TODO update the splash text from LOADING... to LOADING KERNEL..., ALLOCATING MEMORY... and STARTING KERNEL... as boot progresses.
    }
    else
    {
        DebugGopAvailable = FALSE;
    }
    //END GOP

    Status = load_kernel(ImageHandle, &KernelAddress, &KernelSize);
    if (EFI_ERROR(Status))
        return Status;

    Status = prepare_transition(&TrampolineAddress);
    if (EFI_ERROR(Status))
        return Status;


    // Allocate a dedicated physical stack for the mode transition.
    Status = allocate_transition_stack(&TransitionStackAddress, &TransitionStackTop);
    if (EFI_ERROR(Status))
        return Status;


    Status = reserve_kernel_stack();
    if (EFI_ERROR(Status))
        return Status;

    Status = allocate_boot_info(&BootInfo, &BootInfoAddress);
    if (EFI_ERROR(Status))
        return Status;

    //BEGIN ACPI
    EFI_PHYSICAL_ADDRESS AcpiRsdpAddress;
    AcpiRsdpAddress = find_uefi_acpi_rsdp(SystemTable);
    BootInfo->acpi_rsdp_address = (uint64_t)AcpiRsdpAddress;    // Populate BOOT_INFO
    //END ACPI

    if (DebugGopAvailable)
    {
        Status = discover_framebuffer(BootInfo);

        if (EFI_ERROR(Status))
        {
            DebugGopAvailable = FALSE;

            BootInfo->framebuffer_address = 0;
            BootInfo->framebuffer_size = 0;
            BootInfo->framebuffer_width = 0;
            BootInfo->framebuffer_height = 0;
            BootInfo->framebuffer_pitch = 0;
            BootInfo->framebuffer_format = 0;
            BootInfo->flags &= ~BOOT_FLAG_GOP_AVAILABLE;
        }
    }

    Status = reserve_kernel_memory(ImageHandle, BootInfo);
    if (EFI_ERROR(Status))
        return Status;

    if (KernelAddress != RAM_KERNEL_LOAD)
        return EFI_LOAD_ERROR;

    if (KernelAddress > UEFI_MAX_PHYSICAL_ADDRESS || TrampolineAddress > UEFI_MAX_PHYSICAL_ADDRESS || BootInfoAddress > UEFI_MAX_PHYSICAL_ADDRESS)
        return EFI_UNSUPPORTED;

    if (RAM_STACK_TOP > UEFI_MAX_PHYSICAL_ADDRESS)
        return EFI_UNSUPPORTED;

    Transition = (TRANSITION_FUNC)(UINTN)TrampolineAddress;

    // 🐩 Disable watchdog
    Status = uefi_call_wrapper(
        BS->SetWatchdogTimer,
        4,
        0,
        0,
        0,
        NULL
    );

    if (EFI_ERROR(Status) && Status != EFI_UNSUPPORTED)
        return Status;

    if (KernelAddress != RAM_KERNEL_LOAD)
        return EFI_LOAD_ERROR;

    if (TrampolineAddress == 0 || TrampolineAddress > UEFI_MAX_PHYSICAL_ADDRESS)
        return EFI_UNSUPPORTED;

    if (BootInfoAddress == 0 || BootInfoAddress > UEFI_MAX_PHYSICAL_ADDRESS)
        return EFI_UNSUPPORTED;

    if (RAM_STACK_TOP > UEFI_MAX_PHYSICAL_ADDRESS)
        return EFI_UNSUPPORTED;

    if (KernelSize == 0 || KernelSize > RAM_KERNEL_MAX_END - RAM_KERNEL_LOAD)
        return EFI_BAD_BUFFER_SIZE;

    if (TrampolineAddress + (transition_blob_end - transition_blob_start) > 0x100000000ULL)
        return EFI_UNSUPPORTED;

    if (KernelAddress == 0 ||
        KernelAddress > UINT32_MAX ||
        KernelSize == 0 ||
        KernelSize > RAM_KERNEL_MAX_END - RAM_KERNEL_LOAD ||
        KernelSize > 0x100000000ULL - KernelAddress)
        return EFI_UNSUPPORTED;

    if (TrampolineAddress == 0 ||
        TrampolineAddress > UINT32_MAX ||
        BootInfoAddress == 0 ||
        BootInfoAddress > UINT32_MAX)
        return EFI_UNSUPPORTED;

    if (RAM_STACK_BOTTOM == 0 ||
        RAM_STACK_TOP <= RAM_STACK_BOTTOM ||
        RAM_STACK_TOP > UINT32_MAX ||
        (RAM_STACK_TOP & 0xFULL) != 0)
        return EFI_UNSUPPORTED;

    if ((TrampolineAddress & 0xFFFULL) != 0)
        return EFI_UNSUPPORTED;

    if ((TrampolineAddress +
        (transition_blob_end - transition_blob_start)) > 0x100000000ULL)
        return EFI_UNSUPPORTED;

    if (TransitionStackTop == 0 ||
        TransitionStackTop > UINT32_MAX ||
        (TransitionStackTop & 0xFULL) != 0)
    {
        return EFI_UNSUPPORTED;
    }

    Status = exit_boot_services(ImageHandle, BootInfo);

    if (EFI_ERROR(Status))
        return Status;


    // C function-pointer call that transfers execution into the assembly trampoline (transition.asm).
    Transition((UINT64)KernelAddress, RAM_STACK_TOP, (UINT64)BootInfoAddress, (UINT64)TransitionStackTop);

    __builtin_unreachable(); // NOTE: Execution can never reach this point.

    for (;;)
        __asm__ volatile ("cli; hlt");

    return EFI_SUCCESS;
}

//END ULTIMA VERSION
































//BEGIN Splash Screen 🫟

typedef struct
{
    UINT8 r;
    UINT8 g;
    UINT8 b;
} SPLASH_COLOR;


// ============================================================
// PIXEL
// ============================================================

static void splash_pixel(
    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
    UINT32 X,
    UINT32 Y,
    SPLASH_COLOR Color)
{
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info;
    volatile UINT8 *Framebuffer;
    UINTN Offset;

    Info = Gop->Mode->Info;

    if (X >= Info->HorizontalResolution ||
        Y >= Info->VerticalResolution)
        return;

    Offset = ((UINTN)Y * Info->PixelsPerScanLine + X) * 4;

    Framebuffer =
    (volatile UINT8 *)(UINTN)Gop->Mode->FrameBufferBase;

    if (Info->PixelFormat == PixelRedGreenBlueReserved8BitPerColor)
    {
        Framebuffer[Offset + 0] = Color.r;
        Framebuffer[Offset + 1] = Color.g;
        Framebuffer[Offset + 2] = Color.b;
    }
    else if (Info->PixelFormat == PixelBlueGreenRedReserved8BitPerColor)
    {
        Framebuffer[Offset + 0] = Color.b;
        Framebuffer[Offset + 1] = Color.g;
        Framebuffer[Offset + 2] = Color.r;
    }

    Framebuffer[Offset + 3] = 0;
}


// ============================================================
// RECTANGLE
// ============================================================

static void splash_rect(
    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
    UINT32 X,
    UINT32 Y,
    UINT32 Width,
    UINT32 Height,
    SPLASH_COLOR Color)
{
    UINT32 px;
    UINT32 py;

    for (py = Y; py < Y + Height; py++)
        for (px = X; px < X + Width; px++)
            splash_pixel(Gop, px, py, Color);
}


// ============================================================
// HORIZONTAL LINE
// ============================================================

static void splash_hline(
    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
    UINT32 X,
    UINT32 Y,
    UINT32 Width,
    SPLASH_COLOR Color)
{
    splash_rect(Gop, X, Y, Width, 1, Color);
}


// ============================================================
// VERTICAL LINE
// ============================================================

static void splash_vline(
    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
    UINT32 X,
    UINT32 Y,
    UINT32 Height,
    SPLASH_COLOR Color)
{
    splash_rect(Gop, X, Y, 1, Height, Color);
}


// ============================================================
// DRAW CHARACTER USING EXISTING FONT
//
// Uses font_table from font.c.
//
// ASCII: 32-127
// Glyph: 8x8
// Bit 7 = leftmost pixel
// ============================================================

static void splash_draw_char(
    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
    UINT32 X,
    UINT32 Y,
    UINT8 Character,
    UINT32 Scale,
    SPLASH_COLOR Color)
{
    UINT32 Row;
    UINT32 Column;
    UINTN Offset;
    UINT8 Bits;

    if (Character < FONT_FIRST_CHAR ||
        Character > FONT_LAST_CHAR)
        return;

    Offset =
    (UINTN)(Character - FONT_FIRST_CHAR) *
    FONT_GLYPH_SIZE;

    for (Row = 0; Row < FONT_GLYPH_SIZE; Row++)
    {
        Bits = font_table[Offset + Row];

        for (Column = 0; Column < FONT_GLYPH_SIZE; Column++)
        {
            if (Bits & (0x80 >> Column))
            {
                splash_rect(
                    Gop,
                    X + Column * Scale,
                    Y + Row * Scale,
                    Scale,
                    Scale,
                    Color);
            }
        }
    }
}

// ============================================================
// DRAW HEX
// ============================================================

static void debug_draw_hex_digit(
    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
    UINT32 X,
    UINT32 Y,
    UINT8 Digit,
    UINT32 Scale,
    SPLASH_COLOR Color)
{
    static const char Hex[] = "0123456789ABCDEF";

    splash_draw_char(
        Gop,
        X,
        Y,
        (UINT8)Hex[Digit & 0x0F],
                     Scale,
                     Color);
}

static void debug_draw_hex64(
    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
    UINT32 X,
    UINT32 Y,
    UINT64 Value,
    UINT32 Scale,
    SPLASH_COLOR Color)
{
    INT32 i;

    for (i = 15; i >= 0; i--)
    {
        UINT8 Digit = (UINT8)((Value >> (i * 4)) & 0x0F);

        debug_draw_hex_digit(
            Gop,
            X,
            Y,
            Digit,
            Scale,
            Color);

        X += FONT_GLYPH_SIZE * Scale;
    }
}

// ============================================================
// DRAW SPECIAL CHARACTER
//
// Uses font_special_table from font.c.
//
// Available:
//   FONT_SPECIAL_SPIKY_BALL
//   FONT_SPECIAL_HEART
// ============================================================

static void splash_draw_special(
    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
    UINT32 X,
    UINT32 Y,
    UINT32 Glyph,
    UINT32 Scale,
    SPLASH_COLOR Color)
{
    UINT32 Row;
    UINT32 Column;
    UINTN Offset;
    UINT8 Bits;

    if (Glyph >= FONT_SPECIAL_COUNT)
        return;

    Offset = (UINTN)Glyph * FONT_GLYPH_SIZE;

    for (Row = 0; Row < FONT_GLYPH_SIZE; Row++)
    {
        Bits = font_special_table[Offset + Row];

        for (Column = 0; Column < FONT_GLYPH_SIZE; Column++)
        {
            if (Bits & (0x80 >> Column))
            {
                splash_rect(
                    Gop,
                    X + Column * Scale,
                    Y + Row * Scale,
                    Scale,
                    Scale,
                    Color);
            }
        }
    }
}


// ============================================================
// DRAW STRING
//
// Uses the existing shared font.
//
// X, Y = original 320x240 splash coordinates.
// Scale = GOP framebuffer scaling.
// ============================================================

static void splash_draw_string(
    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
    UINT32 X,
    UINT32 Y,
    UINT32 Scale,
    const char *String,
    SPLASH_COLOR Color)
{
    while (*String)
    {
        splash_draw_char(
            Gop,
            X,
            Y,
            (UINT8)*String,
                         Scale,
                         Color);

        X += FONT_GLYPH_SIZE * Scale;

        String++;
    }
}

//DE-BUG

static void debug_draw_register_at(
    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
    UINT32 X,
    UINT32 Y,
    const char *Name,
    UINT64 Value,
    UINT32 ValueOffset,
    UINT32 Scale,
    SPLASH_COLOR Color)
{
    splash_draw_string(
        Gop,
        X,
        Y,
        Scale,
        Name,
        Color);

    debug_draw_hex64(
        Gop,
        X + ValueOffset * Scale,
        Y,
        Value,
        Scale,
        Color);
}

static void debug_draw_register(
    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
    UINT32 X,
    UINT32 Y,
    const char *Name,
    UINT64 Value,
    UINT32 Scale,
    SPLASH_COLOR Color)
{
    debug_draw_register_at(
        Gop,
        X,
        Y,
        Name,
        Value,
        64,
        Scale,
        Color);
}

static void debug_update_cr0(
    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
    UINT64 CR0)
{
    UINT32 Width;
    UINT32 Scale;

    SPLASH_COLOR Green = { 100, 255, 120 };

    Width = Gop->Mode->Info->HorizontalResolution;

    Scale = Width / 640;

    if (Scale == 0)
        Scale = 1;

    // Position of CR0 BEFORE PG OFF in the diagnostics screen.
    debug_draw_register_at(
        Gop,
        20 * Scale,
        300 * Scale,
        "CR0 BEFORE PG OFF:",
        CR0,
        152,
        Scale,
        Green);
}

static void debug_draw_cpu_state(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, const CPU_STATE *State)
{
    UINT32 Width;
    UINT32 Height;
    UINT32 Scale;

    UINT32 X;
    UINT32 Y;

    SPLASH_COLOR Background = { 20, 20, 28 };
    SPLASH_COLOR White      = { 255, 255, 255 };
    SPLASH_COLOR Accent     = { 255, 97, 0 };
    SPLASH_COLOR Green      = { 100, 255, 120 };
    SPLASH_COLOR Red        = { 255, 80, 80 };

    Width = Gop->Mode->Info->HorizontalResolution;
    Height = Gop->Mode->Info->VerticalResolution;

    Scale = Width / 640;

    if (Scale == 0)
        Scale = 1;

    X = 20 * Scale;
    Y = 12 * Scale;

    // Background

    splash_rect(
        Gop,
        0,
        0,
        Width,
        Height,
        Background);

    // Header

    splash_draw_string(
        Gop,
        X,
        Y,
        Scale,
        "PENETRIZZEL CPU DIAGNOSTICS",
        Accent);

    Y += 18 * Scale;

    splash_draw_string(
        Gop,
        X,
        Y,
        Scale,
        "STATE BEFORE EXITBOOT SERVICES",
        White);

    Y += 22 * Scale;

    // Register values

    debug_draw_register(Gop, X, Y, "CR0:", State->CR0, Scale, White);
    Y += 16 * Scale;

    debug_draw_register(Gop, X, Y, "CR3:", State->CR3, Scale, White);
    Y += 16 * Scale;

    debug_draw_register(Gop, X, Y, "CR4:", State->CR4, Scale, White);
    Y += 16 * Scale;

    debug_draw_register(Gop, X, Y, "EFER:", State->EFER, Scale, White);
    Y += 16 * Scale;

    debug_draw_register(Gop, X, Y, "RFLAGS:", State->RFLAGS, Scale, White);
    Y += 22 * Scale;

    // CR4 feature flags

    splash_draw_string(
        Gop, X, Y, Scale, "CR4 FEATURES:", Accent);

    Y += 16 * Scale;

    splash_draw_string(
        Gop, X, Y, Scale, "PAE:", White);

    splash_draw_string(
        Gop,
        X + 64 * Scale,
        Y,
        Scale,
        (State->CR4 & (1ULL << 5)) ? "ON" : "OFF",
                       (State->CR4 & (1ULL << 5)) ? Green : Red);

    splash_draw_string(
        Gop,
        X + 112 * Scale,
        Y,
        Scale,
        "LA57:",
        White);

    splash_draw_string(
        Gop,
        X + 160 * Scale,
        Y,
        Scale,
        (State->CR4 & (1ULL << 12)) ? "ON" : "OFF",
                       (State->CR4 & (1ULL << 12)) ? Green : Red);

    Y += 16 * Scale;

    splash_draw_string(
        Gop, X, Y, Scale, "PCIDE:", White);

    splash_draw_string(
        Gop,
        X + 64 * Scale,
        Y,
        Scale,
        (State->CR4 & (1ULL << 17)) ? "ON" : "OFF",
                       (State->CR4 & (1ULL << 17)) ? Green : Red);

    splash_draw_string(
        Gop,
        X + 112 * Scale,
        Y,
        Scale,
        "CET:",
        White);

    splash_draw_string(
        Gop,
        X + 160 * Scale,
        Y,
        Scale,
        (State->CR4 & (1ULL << 23)) ? "ON" : "OFF",
                       (State->CR4 & (1ULL << 23)) ? Green : Red);

    Y += 22 * Scale;

    // EFER feature flags

    splash_draw_string(
        Gop, X, Y, Scale, "EFER FEATURES:", Accent);

    Y += 16 * Scale;

    splash_draw_string(
        Gop, X, Y, Scale, "LME:", White);

    splash_draw_string(
        Gop,
        X + 48 * Scale,
        Y,
        Scale,
        (State->EFER & (1ULL << 8)) ? "ON" : "OFF",
                       (State->EFER & (1ULL << 8)) ? Green : Red);

    splash_draw_string(
        Gop,
        X + 112 * Scale,
        Y,
        Scale,
        "LMA:",
        White);

    splash_draw_string(
        Gop,
        X + 160 * Scale,
        Y,
        Scale,
        (State->EFER & (1ULL << 10)) ? "ON" : "OFF",
                       (State->EFER & (1ULL << 10)) ? Green : Red);

    Y += 16 * Scale;

    splash_draw_string(
        Gop, X, Y, Scale, "NXE:", White);

    splash_draw_string(
        Gop,
        X + 48 * Scale,
        Y,
        Scale,
        (State->EFER & (1ULL << 11)) ? "ON" : "OFF",
                       (State->EFER & (1ULL << 11)) ? Green : Red);

    // ========================================================
    // TRANSITION DIAGNOSTICS
    // ========================================================

    Y += 22 * Scale;

    splash_draw_string(
        Gop,
        X,
        Y,
        Scale,
        "TRANSITION DIAGNOSTICS:",
        Accent);

    Y += 18 * Scale;

    // Trampoline physical address

    debug_draw_register_at(
        Gop,
        X,
        Y,
        "TRAMP PHYS:",
        State->TrampolinePhysical,
        96,
        Scale,
        White);

    Y += 18 * Scale;

    // Trampoline runtime / linear address

    debug_draw_register_at(
        Gop,
        X,
        Y,
        "TRAMP LINEAR:",
        State->TrampolineRuntime,
        112,
        Scale,
        White);

    Y += 18 * Scale;

    // CR0 immediately before transition

    debug_draw_register_at(
        Gop,
        X,
        Y,
        "CR0 BEFORE PG OFF:",
        State->CR0BeforePagingOff,
        152,
        Scale,
        Green);

    // Draw additional addresses
    Y += 18 * Scale;

    debug_draw_register_at(
        Gop,
        X,
        Y,
        "KERNEL:",
        State->KernelAddress,
        96,
        Scale,
        White);

    Y += 18 * Scale;

    debug_draw_register_at(
        Gop,
        X,
        Y,
        "STACK TOP:",
        State->StackTop,
        96,
        Scale,
        White);

    Y += 18 * Scale;

    debug_draw_register_at(
        Gop,
        X,
        Y,
        "BOOT INFO:",
        State->BootInfoAddress,
        96,
        Scale,
        White);

    Y += 18 * Scale;

    splash_draw_string(
        Gop,
        X,
        Y,
        Scale,
        State->BootInfoAddress <= UEFI_MAX_PHYSICAL_ADDRESS ? "BOOT INFO BELOW 4 GB: YES" : "BOOT INFO BELOW 4 GB: NO",
        State->BootInfoAddress <= UEFI_MAX_PHYSICAL_ADDRESS ? Green : Red);

}

// ============================================================
// EXCEPTION NAMES
// ============================================================

static const char *debug_exception_name(UINT32 Vector)
{
    static const char *Names[32] =
    {
        "DIVIDE ERROR",
        "DEBUG",
        "NMI",
        "BREAKPOINT",
        "OVERFLOW",
        "BOUND RANGE",
        "INVALID OPCODE",
        "DEVICE NOT AVAILABLE",
        "DOUBLE FAULT",
        "COPROCESSOR SEGMENT",
        "INVALID TSS",
        "SEGMENT NOT PRESENT",
        "STACK SEGMENT FAULT",
        "GENERAL PROTECTION FAULT",
        "PAGE FAULT",
        "RESERVED",
        "X87 FLOATING POINT",
        "ALIGNMENT CHECK",
        "MACHINE CHECK",
        "SIMD FLOATING POINT",
        "VIRTUALIZATION",
        "CONTROL PROTECTION",
        "RESERVED",
        "RESERVED",
        "RESERVED",
        "RESERVED",
        "RESERVED",
        "RESERVED",
        "HYPERVISOR INJECTION",
        "VMM COMMUNICATION",
        "SECURITY EXCEPTION",
        "RESERVED"
    };

    if (Vector >= 32)
        return "UNKNOWN EXCEPTION";

    return Names[Vector];
}


// ============================================================
// READ CR2
// ============================================================

static UINT64 debug_read_cr2(void)
{
    UINT64 Value;

    __asm__ volatile (
        "mov %%cr2, %0"
        : "=r"(Value)
    );

    return Value;
}


// ============================================================
// DRAW EXCEPTION SCREEN
// ============================================================

static void debug_draw_exception(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, const EXCEPTION_STATE *State)
{
    UINT32 Width;
    UINT32 Height;
    UINT32 Scale;

    UINT32 X;
    UINT32 Y;

    SPLASH_COLOR Background = { 20, 10, 15 };
    SPLASH_COLOR White      = { 255, 255, 255 };
    SPLASH_COLOR Accent     = { 255, 70, 40 };
    SPLASH_COLOR Yellow     = { 255, 210, 80 };
    SPLASH_COLOR Green      = { 100, 255, 120 };

    Width = Gop->Mode->Info->HorizontalResolution;
    Height = Gop->Mode->Info->VerticalResolution;

    Scale = Width / 640;

    if (Scale == 0)
        Scale = 1;

    X = 20 * Scale;
    Y = 16 * Scale;

    // --------------------------------------------------------
    // BACKGROUND
    // --------------------------------------------------------

    splash_rect(
        Gop,
        0,
        0,
        Width,
        Height,
        Background);

    // --------------------------------------------------------
    // HEADER
    // --------------------------------------------------------

    splash_draw_string(
        Gop,
        X,
        Y,
        Scale,
        "KERNEL EXCEPTION",
        Accent);

    Y += 24 * Scale;

    splash_draw_string(
        Gop,
        X,
        Y,
        Scale,
        debug_exception_name(State->Vector),
                       Yellow);

    Y += 28 * Scale;

    // --------------------------------------------------------
    // EXCEPTION INFORMATION
    // --------------------------------------------------------

    debug_draw_register_at(
        Gop, X, Y,
        "VECTOR:",
        State->Vector,
        96,
        Scale,
        White);

    Y += 22 * Scale;

    debug_draw_register_at(
        Gop, X, Y,
        "ERROR CODE:",
        State->ErrorCode,
        96,
        Scale,
        White);

    Y += 28 * Scale;

    // --------------------------------------------------------
    // CPU EXCEPTION FRAME
    // --------------------------------------------------------

    splash_draw_string(
        Gop,
        X,
        Y,
        Scale,
        "CPU EXCEPTION FRAME:",
        Accent);

    Y += 22 * Scale;

    debug_draw_register_at(
        Gop, X, Y,
        "EIP:",
        State->EIP,
        96,
        Scale,
        White);

    Y += 22 * Scale;

    debug_draw_register_at(
        Gop, X, Y,
        "CS:",
        State->CS,
        96,
        Scale,
        White);

    Y += 22 * Scale;

    debug_draw_register_at(
        Gop, X, Y,
        "EFLAGS:",
        State->EFLAGS,
        96,
        Scale,
        White);

    Y += 28 * Scale;

    // --------------------------------------------------------
    // PAGE FAULT INFORMATION
    // --------------------------------------------------------

    splash_draw_string(
        Gop,
        X,
        Y,
        Scale,
        "MEMORY DIAGNOSTICS:",
        Accent);

    Y += 22 * Scale;

    debug_draw_register_at(
        Gop, X, Y,
        "CR2:",
        State->CR2,
        96,
        Scale,
        State->Vector == 14 ? Accent : Green);

    Y += 30 * Scale;

    // --------------------------------------------------------
    // HALT MESSAGE
    // --------------------------------------------------------

    splash_draw_string(
        Gop,
        X,
        Y,
        Scale,
        "SYSTEM HALTED",
        Accent);

    Y += 20 * Scale;

    splash_draw_string(
        Gop,
        X,
        Y,
        Scale,
        "EXCEPTION CAPTURED - SAFE TO POWER OFF",
        White);
}

// 64-bit exception handler
static void __attribute__((ms_abi, noreturn)) exception_handler(const EXCEPTION_STATE *State)
{
    EXCEPTION_STATE LocalState;

    LocalState = *State;

    if (DebugGopAvailable)
    {
        if (LocalState.Vector != 14)
            LocalState.CR2 = 0;

        debug_draw_exception(&GopCopy, &LocalState);
    }

    for (;;)
        __asm__ volatile ("cli; hlt");
}

//BEGIN memory-map diagnostic
// ============================================================
// UEFI MEMORY MAP DIAGNOSTICS
//
// PAGED MEMORY MAP DISPLAY
//
// - 100 descriptors per page
// - Up to 800 descriptors displayed
// - 8 seconds between pages
// - Automatic 1, 2 or 3 column layout
// - Every descriptor displayed exactly once
// - Dynamic vertical-space validation
//
// GNU-EFI / CLANG COMPATIBLE
// ============================================================

#ifndef UEFI_STR
#define UEFI_STR(s) ((const CHAR16 *)u##s)
#endif


// ============================================================
// CONFIGURATION
// ============================================================

#define DEBUG_MEMORY_PAGE_SIZE  100
#define DEBUG_MEMORY_MAX        800

// UEFI Stall uses MICROSECONDS.
//
// 8 seconds = 8,000,000 microseconds.

#define DEBUG_MEMORY_DELAY_US   8000000


// ============================================================
// MEMORY TYPE NAMES
// ============================================================

static const CHAR16 *debug_memory_type_name(UINT32 Type)
{
    switch (Type)
    {
        case EfiReservedMemoryType:       return UEFI_STR("Reserved");
        case EfiLoaderCode:               return UEFI_STR("LoaderCode");
        case EfiLoaderData:               return UEFI_STR("LoaderData");
        case EfiBootServicesCode:         return UEFI_STR("BootCode");
        case EfiBootServicesData:         return UEFI_STR("BootData");
        case EfiRuntimeServicesCode:      return UEFI_STR("RuntimeCode");
        case EfiRuntimeServicesData:      return UEFI_STR("RuntimeData");
        case EfiConventionalMemory:       return UEFI_STR("Conventional");
        case EfiUnusableMemory:           return UEFI_STR("Unusable");
        case EfiACPIReclaimMemory:        return UEFI_STR("ACPIReclaim");
        case EfiACPIMemoryNVS:            return UEFI_STR("ACPINVS");
        case EfiMemoryMappedIO:           return UEFI_STR("MMIO");
        case EfiMemoryMappedIOPortSpace:  return UEFI_STR("MMIOPort");
        case EfiPalCode:                  return UEFI_STR("PalCode");
        case EfiPersistentMemory:         return UEFI_STR("Persistent");

        default:                          return UEFI_STR("Unknown");
    }
}


// ============================================================
// FORMAT MEMORY SIZE
// ============================================================

static VOID debug_format_memory_size(
    UINT64 Bytes,
    CHAR16 *Buffer,
    UINTN BufferSize)
{
    if (Bytes >= (1024ULL * 1024 * 1024))
    {
        UnicodeSPrint(
            Buffer,
            BufferSize,
            UEFI_STR("%lu GiB"),
                      (UINT64)(Bytes / (1024ULL * 1024 * 1024)));
    }
    else if (Bytes >= (1024ULL * 1024))
    {
        UnicodeSPrint(
            Buffer,
            BufferSize,
            UEFI_STR("%lu MiB"),
                      (UINT64)(Bytes / (1024ULL * 1024)));
    }
    else if (Bytes >= 1024)
    {
        UnicodeSPrint(
            Buffer,
            BufferSize,
            UEFI_STR("%lu KiB"),
                      (UINT64)(Bytes / 1024));
    }
    else
    {
        UnicodeSPrint(
            Buffer,
            BufferSize,
            UEFI_STR("%lu B"),
                      Bytes);
    }
}


// ============================================================
// SET TEXT CURSOR POSITION
// ============================================================

static VOID debug_set_cursor(UINTN X, UINTN Y)
{
    uefi_call_wrapper(
        ST->ConOut->SetCursorPosition,
        3,
        ST->ConOut,
        X,
        Y);
}


// ============================================================
// PRINT ONE MEMORY DESCRIPTOR
// ============================================================

static VOID debug_print_memory_descriptor(
    EFI_MEMORY_DESCRIPTOR *Descriptor,
    UINTN X,
    UINTN Y)
{
    UINT64 SizeBytes;

    CHAR16 SizeString[24];

    if (Descriptor->NumberOfPages >
        UINT64_MAX / UEFI_PAGE_SIZE)
        return;

    SizeBytes =
    Descriptor->NumberOfPages * UEFI_PAGE_SIZE;

    debug_format_memory_size(
        SizeBytes,
        SizeString,
        sizeof(SizeString));

    debug_set_cursor(X, Y);

    Print(
        UEFI_STR("%-13s %016lx %-10s"),
          debug_memory_type_name(Descriptor->Type),
          (UINT64)Descriptor->PhysicalStart,
          SizeString);
}


static VOID debug_print_memory_map(
    EFI_MEMORY_DESCRIPTOR *MemoryMap,
    UINTN MemoryMapSize,
    UINTN DescriptorSize)
{
    UINTN TotalCount;
    UINTN DisplayCount;
    UINTN DisplayedCount;

    UINTN Page;
    UINTN PageCount;
    UINTN PageOffset;

    UINTN Start;
    UINTN End;

    UINTN PageDescriptors;

    UINTN Columns;
    UINTN Rows;

    UINTN ColumnWidth;
    UINTN ColumnCount;

    UINTN AvailableRows;
    UINTN DescriptorsPerColumn;

    UINTN BatchCount;
    UINTN BatchStart;
    UINTN BatchEnd;
    UINTN BatchDescriptors;

    UINTN i;
    UINTN Column;
    UINTN Row;

    UINTN X;
    UINTN Y;

    EFI_MEMORY_DESCRIPTOR *Descriptor;

    EFI_STATUS Status;

    // --------------------------------------------------------
    // VALIDATE MEMORY MAP
    // --------------------------------------------------------

    if (MemoryMap == NULL ||
        MemoryMapSize == 0 ||
        DescriptorSize < sizeof(EFI_MEMORY_DESCRIPTOR) ||
        MemoryMapSize % DescriptorSize != 0)
    {
        Print(UEFI_STR("INVALID UEFI MEMORY MAP"));
        return;
    }

    TotalCount = MemoryMapSize / DescriptorSize;

    DisplayCount = TotalCount;

    if (DisplayCount > DEBUG_MEMORY_MAX)
        DisplayCount = DEBUG_MEMORY_MAX;

    if (DisplayCount == 0)
    {
        Print(UEFI_STR("EMPTY MEMORY MAP"));
        return;
    }

    DisplayedCount = 0;

    // --------------------------------------------------------
    // CALCULATE LOGICAL PAGES
    // --------------------------------------------------------

    PageCount =
    (DisplayCount + DEBUG_MEMORY_PAGE_SIZE - 1) /
    DEBUG_MEMORY_PAGE_SIZE;

    // --------------------------------------------------------
    // VALIDATE CONSOLE
    // --------------------------------------------------------

    if (ST == NULL ||
        ST->ConOut == NULL ||
        ST->ConOut->Mode == NULL)
    {
        return;
    }

    Status = uefi_call_wrapper(
        ST->ConOut->QueryMode,
        4,
        ST->ConOut,
        ST->ConOut->Mode->Mode,
        &Columns,
        &Rows);

    if (EFI_ERROR(Status))
    {
        Print(UEFI_STR("FAILED TO QUERY CONSOLE"));
        return;
    }

    if (Columns < 40 || Rows < 6)
    {
        Print(UEFI_STR("CONSOLE TOO SMALL"));
        return;
    }

    // --------------------------------------------------------
    // DETERMINE COLUMN COUNT
    // --------------------------------------------------------

    if (Columns >= 126)
        ColumnCount = 3;
    else if (Columns >= 84)
        ColumnCount = 2;
    else
        ColumnCount = 1;

    ColumnWidth = Columns / ColumnCount;

    // --------------------------------------------------------
    // AVAILABLE DATA ROWS
    // --------------------------------------------------------

    AvailableRows = Rows - 5;

    if (AvailableRows == 0)
    {
        Print(UEFI_STR("NOT ENOUGH VERTICAL SPACE"));
        return;
    }

    // --------------------------------------------------------
    // DISPLAY LOGICAL PAGES
    // --------------------------------------------------------

    for (Page = 0; Page < PageCount; Page++)
    {
        Start = Page * DEBUG_MEMORY_PAGE_SIZE;

        End = Start + DEBUG_MEMORY_PAGE_SIZE;

        if (End > DisplayCount)
            End = DisplayCount;

        PageDescriptors = End - Start;

        // ----------------------------------------------------
        // CALCULATE SCREEN BATCH COUNT
        // ----------------------------------------------------

        BatchCount =
        (PageDescriptors +
        (AvailableRows * ColumnCount) - 1) /
        (AvailableRows * ColumnCount);

        // ----------------------------------------------------
        // DISPLAY EVERY SCREEN BATCH
        // ----------------------------------------------------

        for (PageOffset = 0;
             PageOffset < BatchCount;
        PageOffset++)
             {
                 BatchStart =
                 PageOffset *
                 AvailableRows *
                 ColumnCount;

                 BatchEnd =
                 BatchStart +
                 AvailableRows *
                 ColumnCount;

                 if (BatchEnd > PageDescriptors)
                     BatchEnd = PageDescriptors;

                 BatchDescriptors = BatchEnd - BatchStart;

                 // ------------------------------------------------
                 // CALCULATE ROWS PER COLUMN
                 // ------------------------------------------------

                 DescriptorsPerColumn =
                 (BatchDescriptors + ColumnCount - 1) /
                 ColumnCount;

                 // ------------------------------------------------
                 // CLEAR SCREEN
                 // ------------------------------------------------

                 Status = uefi_call_wrapper(
                     ST->ConOut->ClearScreen,
                     1,
                     ST->ConOut);

                 if (EFI_ERROR(Status))
                     return;

                 // ------------------------------------------------
                 // HEADER
                 // ------------------------------------------------

                 debug_set_cursor(0, 0);

                 Print(
                     UEFI_STR("========== UEFI MEMORY MAP =========="));

                 debug_set_cursor(0, 1);

                 Print(
                     UEFI_STR("PAGE %lu / %lu  SCREEN %lu / %lu"),
                       (UINT64)(Page + 1),
                       (UINT64)PageCount,
                       (UINT64)(PageOffset + 1),
                       (UINT64)BatchCount);

                 debug_set_cursor(0, 2);

                 Print(
                     UEFI_STR("DESCRIPTORS %lu - %lu / %lu"),
                       (UINT64)(Start + BatchStart),
                       (UINT64)(Start + BatchEnd - 1),
                       (UINT64)TotalCount);

                 // ------------------------------------------------
                 // COLUMN HEADERS
                 // ------------------------------------------------

                 for (Column = 0;
                      Column < ColumnCount;
                 Column++)
                      {
                          debug_set_cursor(
                              Column * ColumnWidth,
                              3);

                          Print(
                              UEFI_STR("TYPE          START             SIZE"));
                      }

                      // ------------------------------------------------
                      // PRINT ALL DESCRIPTORS IN THIS BATCH
                      // ------------------------------------------------

                      for (i = BatchStart; i < BatchEnd; i++)
                      {
                          UINTN LocalIndex;

                          LocalIndex = i - BatchStart;

                          Column =
                          LocalIndex / DescriptorsPerColumn;

                          Row =
                          LocalIndex % DescriptorsPerColumn;

                          if (Column >= ColumnCount ||
                              Row >= AvailableRows)
                          {
                              Print(
                                  UEFI_STR("INTERNAL DISPLAY ERROR"));

                              return;
                          }

                          // --------------------------------------------
                          // USE ACTUAL UEFI DESCRIPTOR STRIDE
                          // --------------------------------------------

                          Descriptor =
                          (EFI_MEMORY_DESCRIPTOR *)
                          (
                              (UINT8 *)MemoryMap +
                              (Start + i) * DescriptorSize
                          );

                          X = Column * ColumnWidth;

                          Y = Row + 4;

                          debug_print_memory_descriptor(
                              Descriptor,
                              X,
                              Y);

                          DisplayedCount++;
                      }

                      // ------------------------------------------------
                      // FOOTER
                      // ------------------------------------------------

                      debug_set_cursor(0, Rows - 1);

                      if (PageOffset + 1 < BatchCount)
                      {
                          Print(
                              UEFI_STR("NEXT SCREEN IN 8 SECONDS..."));
                      }
                      else if (Page + 1 < PageCount)
                      {
                          Print(
                              UEFI_STR("NEXT PAGE IN 8 SECONDS..."));
                      }
                      else
                      {
                          Print(
                              UEFI_STR("FINAL MEMORY MAP SCREEN"));
                      }

                      // ------------------------------------------------
                      // WAIT AFTER EVERY SCREEN
                      //
                      // INCLUDING THE FINAL SCREEN.
                      // ------------------------------------------------

                      Status = uefi_call_wrapper(
                          BS->Stall,
                          1,
                          DEBUG_MEMORY_DELAY_US);

                      if (EFI_ERROR(Status))
                          return;
             }
    }

    // --------------------------------------------------------
    // VERIFY DESCRIPTOR ACCOUNTING
    // --------------------------------------------------------

    if (DisplayedCount != DisplayCount)
    {
        uefi_call_wrapper(
            ST->ConOut->ClearScreen,
            1,
            ST->ConOut);

        debug_set_cursor(0, 0);

        Print(
            UEFI_STR("MEMORY MAP DISPLAY COUNT ERROR"));

        debug_set_cursor(0, 2);

        Print(
            UEFI_STR("EXPECTED: %lu"),
              (UINT64)DisplayCount);

        debug_set_cursor(0, 3);

        Print(
            UEFI_STR("DISPLAYED: %lu"),
              (UINT64)DisplayedCount);

        return;
    }

    // --------------------------------------------------------
    // FINAL STATUS
    // --------------------------------------------------------

    uefi_call_wrapper(
        ST->ConOut->ClearScreen,
        1,
        ST->ConOut);

    debug_set_cursor(0, 0);

    Print(
        UEFI_STR("MEMORY MAP DISPLAY COMPLETE"));

    debug_set_cursor(0, 2);

    Print(
        UEFI_STR("DISPLAYED %lu OF %lu DESCRIPTORS"),
          (UINT64)DisplayedCount,
          (UINT64)TotalCount);

    debug_set_cursor(0, 4);

    if (DisplayedCount == TotalCount)
    {
        Print(
            UEFI_STR("ALL MEMORY DESCRIPTORS DISPLAYED"));
    }
    else
    {
        Print(
            UEFI_STR("DISPLAY LIMIT REACHED: %lu"),
              (UINT64)DEBUG_MEMORY_MAX);
    }
}

// ============================================================
// UEFI PRE-EXIT BOOT SERVICES CHECKPOINT
// ============================================================

static void debug_uefi_checkpoint(EFI_PHYSICAL_ADDRESS KernelAddress, EFI_PHYSICAL_ADDRESS TrampolineAddress, EFI_PHYSICAL_ADDRESS StackTop, EFI_PHYSICAL_ADDRESS BootInfoAddress)
{
    Print(UEFI_STR("\r\n"));
    Print(UEFI_STR("========================================\r\n"));
    Print(UEFI_STR("       PENETRIZZEL UEFI CHECKPOINT\r\n"));
    Print(UEFI_STR("========================================\r\n"));

    Print(UEFI_STR("Kernel loaded:       OK\r\n"));
    Print(UEFI_STR("Trampoline prepared: OK\r\n"));
    Print(UEFI_STR("Kernel stack:        OK\r\n"));
    Print(UEFI_STR("BOOT_INFO:           OK\r\n"));
    Print(UEFI_STR("Memory allocations:  OK\r\n"));

    Print(
        UEFI_STR("Kernel address:      0x%lx\r\n"),
          (UINT64)KernelAddress);

    Print(
        UEFI_STR("Trampoline address:  0x%lx\r\n"),
          (UINT64)TrampolineAddress);

    Print(
        UEFI_STR("Stack top:           0x%lx\r\n"),
          (UINT64)StackTop);

    Print(
        UEFI_STR("BOOT_INFO address:   0x%lx\r\n"),
          (UINT64)BootInfoAddress);

    Print(UEFI_STR("\r\n"));
    Print(UEFI_STR("READY FOR ExitBootServices()\r\n"));
    Print(UEFI_STR("SYSTEM HALTED FOR DEBUGGING\r\n"));
}

//END memory-map diagnostic
//DE-BUG









// ============================================================
// DRAW SPLASH SCREEN
// ============================================================

static void splash_draw(
    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop)
{
    UINT32 Width;
    UINT32 Height;
    UINT32 Scale;
    UINT32 X;
    UINT32 Y;

    SPLASH_COLOR Red     = { 255, 0, 0 };
    SPLASH_COLOR DarkRed = { 121, 0, 0 };
    SPLASH_COLOR Accent  = { 255, 97, 0 };
    SPLASH_COLOR White   = { 255, 255, 255 };

    Width = Gop->Mode->Info->HorizontalResolution;
    Height = Gop->Mode->Info->VerticalResolution;

    Scale = Width / 320;

    if (Height / 240 < Scale)
        Scale = Height / 240;

    if (Scale == 0)
        Scale = 1;

    X = (Width - 320 * Scale) / 2;
    Y = (Height - 240 * Scale) / 2;


    // ========================================================
    // BACKGROUND
    // ========================================================

    splash_rect(
        Gop,
        0,
        0,
        Width,
        Height,
        Red);


    // ========================================================
    // OUTER FRAME
    // ========================================================

    splash_rect(Gop, X + 12*Scale, Y + 12*Scale,
                296*Scale, 1*Scale, DarkRed);

    splash_rect(Gop, X + 12*Scale, Y + 227*Scale,
                296*Scale, 1*Scale, DarkRed);

    splash_rect(Gop, X + 12*Scale, Y + 12*Scale,
                1*Scale, 216*Scale, DarkRed);

    splash_rect(Gop, X + 307*Scale, Y + 12*Scale,
                1*Scale, 216*Scale, DarkRed);


    // ========================================================
    // INNER PANEL
    // ========================================================

    splash_rect(Gop, X + 32*Scale, Y + 56*Scale,
                256*Scale, 1*Scale, DarkRed);

    splash_rect(Gop, X + 32*Scale, Y + 171*Scale,
                256*Scale, 1*Scale, DarkRed);

    splash_rect(Gop, X + 32*Scale, Y + 56*Scale,
                1*Scale, 116*Scale, DarkRed);

    splash_rect(Gop, X + 287*Scale, Y + 56*Scale,
                1*Scale, 116*Scale, DarkRed);


    // ========================================================
    // TITLE ACCENT
    // ========================================================

    splash_rect(Gop, X + 96*Scale, Y + 68*Scale,
                128*Scale, 1*Scale, Accent);


    // ========================================================
    // TITLE
    // ========================================================

    splash_draw_string(
        Gop,
        X + 116 * Scale,
        Y + 82 * Scale,
        Scale,
        "PENETRIZZEL",
        White);


    // ========================================================
    // SUBTITLE ACCENT
    // ========================================================

    splash_rect(Gop, X + 136*Scale, Y + 96*Scale,
                48*Scale, 1*Scale, Accent);


    // ========================================================
    // SUBTITLE
    // ========================================================

    splash_draw_string(
        Gop,
        X + 116 * Scale,
        Y + 104 * Scale,
        Scale,
        "SYSTEM BOOT",
        White);


    // ========================================================
    // LOADING STATUS
    // ========================================================

    splash_draw_string(
        Gop,
        X + 124 * Scale,
        Y + 124 * Scale,
        Scale,
        "LOADING...",
        White);


    // ========================================================
    // SEGMENTED LOADING INDICATOR
    // ========================================================

    // Top and bottom borders.

    splash_rect(Gop, X + 60*Scale, Y + 146*Scale,
                200*Scale, 1*Scale, DarkRed);

    splash_rect(Gop, X + 60*Scale, Y + 159*Scale,
                200*Scale, 1*Scale, DarkRed);

    // Left and right borders.

    splash_rect(Gop, X + 60*Scale, Y + 146*Scale,
                1*Scale, 14*Scale, DarkRed);

    splash_rect(Gop, X + 259*Scale, Y + 146*Scale,
                1*Scale, 14*Scale, DarkRed);

    // Six white segments.

    splash_rect(Gop, X + 68*Scale, Y + 150*Scale,
                24*Scale, 3*Scale, White);

    splash_rect(Gop, X + 97*Scale, Y + 150*Scale,
                24*Scale, 3*Scale, White);

    splash_rect(Gop, X + 126*Scale, Y + 150*Scale,
                24*Scale, 3*Scale, White);

    splash_rect(Gop, X + 155*Scale, Y + 150*Scale,
                24*Scale, 3*Scale, White);

    splash_rect(Gop, X + 184*Scale, Y + 150*Scale,
                24*Scale, 3*Scale, White);

    splash_rect(Gop, X + 213*Scale, Y + 150*Scale,
                24*Scale, 3*Scale, White);


    // ========================================================
    // PIXEL-ART CORNER DECORATIONS
    // ========================================================

    // Upper-left.

    splash_pixel(Gop, X + 24*Scale, Y + 28*Scale, Accent);
    splash_pixel(Gop, X + 28*Scale, Y + 28*Scale, Accent);
    splash_pixel(Gop, X + 24*Scale, Y + 32*Scale, White);
    splash_pixel(Gop, X + 28*Scale, Y + 32*Scale, White);
    splash_pixel(Gop, X + 32*Scale, Y + 32*Scale, Accent);

    // Upper-right.

    splash_pixel(Gop, X + 288*Scale, Y + 28*Scale, Accent);
    splash_pixel(Gop, X + 292*Scale, Y + 28*Scale, White);
    splash_pixel(Gop, X + 296*Scale, Y + 28*Scale, Accent);
    splash_pixel(Gop, X + 292*Scale, Y + 32*Scale, Accent);

    // Lower-left.

    splash_pixel(Gop, X + 24*Scale, Y + 204*Scale, Accent);
    splash_pixel(Gop, X + 28*Scale, Y + 204*Scale, White);
    splash_pixel(Gop, X + 32*Scale, Y + 204*Scale, Accent);
    splash_pixel(Gop, X + 28*Scale, Y + 208*Scale, Accent);

    // Lower-right.

    splash_pixel(Gop, X + 288*Scale, Y + 204*Scale, Accent);
    splash_pixel(Gop, X + 292*Scale, Y + 204*Scale, White);
    splash_pixel(Gop, X + 296*Scale, Y + 204*Scale, Accent);
    splash_pixel(Gop, X + 292*Scale, Y + 208*Scale, Accent);


    // ========================================================
    // FOOTER ACCENT
    // ========================================================

    splash_rect(Gop, X + 88*Scale, Y + 185*Scale,
                144*Scale, 1*Scale, DarkRed);

    splash_rect(Gop, X + 158*Scale, Y + 184*Scale,
                4*Scale, 1*Scale, Accent);


    // ========================================================
    // EXAMPLE SPECIAL GLYPH
    //
    // Uncomment to display heart glyph.
    // ========================================================

    /*
     s plash_draw_spe*cial(
         Gop,
         X + 276 * Scale,
         Y + 82 * Scale,
         FONT_SPECIAL_HEART,
         Scale,
         White);
         */
}

//END Splash Screen
