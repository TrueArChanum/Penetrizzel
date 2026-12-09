
// UEFI.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef PENETRIZZEL_UEFI_H
#define PENETRIZZEL_UEFI_H

#include <efi.h>
#include <efilib.h>
#include <efiprot.h>    // UEFI Graphics Output Protocol (GOP) protocol declarations
#include <stdint.h>

extern CHAR16 UEFI_KERNEL_PATH[];   // L"\\kernel.bin"
extern CHAR16 UEFI_ROM_PATH[];      // L"\\ROM.bin"
extern CHAR16 UEFI_ROM_BACKUP_PATH[];
extern CHAR16 UEFI_AUDIO_PATH[];    // L"\\twilight_chess.audio.lz4"

#define UEFI_PAGE_SIZE         4096ULL
#define UEFI_MEMORY_MAP_SIZE   (128 * 1024)     // NOTE: Preallocate sufficient memory-map capacity before entering the final retry loop.

// NOTE: lowest, bootable [on QEMU, i5 Laptop] address 0x09FFFFFFULL ~160 MiB
#define UEFI_MAX_PHYSICAL_ADDRESS   0xFFFFFFFFULL // below 4 GiB for 32-bit compatibility

// 💩 GOP framebuffer is generally a hardware-provided framebuffer aperture, exposed to the CPU through a physical address.
// GPU exposes a physical address range that the CPU can access. UEFI's GOP tells where that range is. GOP framebuffer is not allocated by AllocatePages() calls.
#define GOP_MAX_PHYSICAL_ADDRESS   0xFFFFFFFFULL    //original: 0xFFFFFFFFULL; NOTE: i guess the FB address on my Ryzen9 is: 0xA000000FULL, framebuffer begins at 2.5 GiB
#define GOP_MAX_PIXEL_AREA         16777216U

extern uint8_t transition_blob_start[];
extern uint8_t transition_blob_end[];

// NOTE: prevent the compiler from f******* up the code...
//typedef void (__attribute__((ms_abi, noreturn)) *TRANSITION_FUNC)(
typedef void (__attribute__((ms_abi)) *TRANSITION_FUNC)(
    uint64_t kernel_address,
    uint64_t stack_top,
    uint64_t boot_info_address,
    uint64_t transition_stack_top
);

//HACK to fix Ryzen9; hardcode stuff:
#define UEFI_BOOT_INFO_ADDRESS   0x0C3FF000ULL  // 196 MiB − 4 KiB      · One 4 KiB page
#define UEFI_TRAMPOLINE_ADDRESS  0x0C400000ULL  // 196 MiB              · One 4 KiB page


#endif
