
// BOOT_INFO.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef PENETRIZZEL_BOOT_INFO_H
#define PENETRIZZEL_BOOT_INFO_H

#include <stdint.h>

#define BOOT_INFO_VERSION          3

#define BOOT_SOURCE_BIOS           1
#define BOOT_SOURCE_UEFI           2

#define BOOT_FLAG_GOP_AVAILABLE    (1U << 0)

#define GOP_PIXEL_RGB_RESERVED_8   0U
#define GOP_PIXEL_BGR_RESERVED_8   1U
#define GOP_PIXEL_BIT_MASK         2U
#define GOP_PIXEL_BLT_ONLY         3U

typedef struct
{
    uint32_t version;
    uint32_t size;

    uint32_t boot_source;
    uint32_t memory_map_count;

    uint64_t memory_map_address;
    uint64_t memory_map_size;

    uint32_t memory_descriptor_size;
    uint32_t memory_descriptor_version;

    uint32_t reserved0;
    uint32_t reserved1; // explicitly occupies bytes 44–47.

    uint64_t framebuffer_address;

    uint32_t framebuffer_width;
    uint32_t framebuffer_height;
    uint32_t framebuffer_pitch;
    uint32_t framebuffer_format;

    uint64_t framebuffer_size;

    uint64_t rom_address;
    uint64_t rom_backup_address;

    uint64_t dma_address;
    uint64_t pool_address;

    uint64_t heap_address;
    uint64_t audio_address;

    uint32_t flags;
    uint32_t reserved;

    uint64_t rom_size;
    uint64_t rom_backup_size;
    uint64_t audio_size;

    uint64_t acpi_rsdp_address;

} BOOT_INFO;


#define BOOT_STATIC_ASSERT(name, condition) \
typedef char static_assert_##name[(condition) ? 1 : -1]

BOOT_STATIC_ASSERT(size, sizeof(BOOT_INFO) == 168);
BOOT_STATIC_ASSERT(framebuffer_offset, __builtin_offsetof(BOOT_INFO, framebuffer_address) == 48);
BOOT_STATIC_ASSERT(rom_offset, __builtin_offsetof(BOOT_INFO, rom_address) == 80);
BOOT_STATIC_ASSERT(audio_offset, __builtin_offsetof(BOOT_INFO, audio_address) == 120);
BOOT_STATIC_ASSERT(rom_size_offset, __builtin_offsetof(BOOT_INFO, rom_size) == 136);
BOOT_STATIC_ASSERT(acpi_offset, __builtin_offsetof(BOOT_INFO, acpi_rsdp_address) == 160);

#undef BOOT_STATIC_ASSERT


// _Static_assert(sizeof(BOOT_INFO) == 168, "BOOT_INFO size mismatch");
// _Static_assert(__builtin_offsetof(BOOT_INFO, framebuffer_address) == 48, "BOOT_INFO framebuffer offset mismatch");
// _Static_assert(__builtin_offsetof(BOOT_INFO, rom_address) == 80, "BOOT_INFO ROM offset mismatch");
// _Static_assert(__builtin_offsetof(BOOT_INFO, audio_address) == 120, "BOOT_INFO audio offset mismatch");
// _Static_assert(__builtin_offsetof(BOOT_INFO, rom_size) == 136, "BOOT_INFO ROM size offset mismatch");
// _Static_assert(__builtin_offsetof(BOOT_INFO, acpi_rsdp_address) == 160, "BOOT_INFO ACPI offset mismatch");

#endif
