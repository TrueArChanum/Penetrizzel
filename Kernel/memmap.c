
// memmap.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "memmap.h"
#include "RAM_map.h"
#include "kprintf.h"
#include "UEFI/BOOT_INFO.h"


#define EFI_MEMORY_LOADER_CODE        1U
#define EFI_MEMORY_LOADER_DATA        2U
#define EFI_MEMORY_BOOT_SERVICES_CODE 3U
#define EFI_MEMORY_BOOT_SERVICES_DATA 4U
#define EFI_MEMORY_CONVENTIONAL       7U

#define EFI_PAGE_SIZE                 4096ULL

#define PHYSICAL_ADDRESS_LIMIT        0x100000000ULL

typedef struct
{
    uint64_t base;
    uint64_t length;
    uint32_t type;
    uint32_t acpi;
} __attribute__((packed)) E820Entry;

typedef struct
{
    uint32_t type;
    uint32_t padding;
    uint64_t physical_start;
    uint64_t virtual_start;
    uint64_t number_of_pages;
    uint64_t attributes;
} UEFI_MEMORY_DESCRIPTOR;

extern uint32_t boot_info_ptr;

#define E820_MAX_ENTRIES 128U

static bool e820_is_usable(uintptr_t base, uintptr_t size)
{
    volatile uint16_t *count_ptr = (volatile uint16_t *)RAM_MEMMAP_COUNT;
    volatile E820Entry *entries = (volatile E820Entry *)RAM_MEMMAP_BUFFER;

    uint16_t count = *count_ptr;
    uintptr_t requested_end;
    uint16_t i;

    if (size == 0 || size > UINTPTR_MAX - base)
        return false;

    if (count == 0 || count > E820_MAX_ENTRIES)
        return false;

    requested_end = base + size;

    for (i = 0; i < count; ++i)
    {
        uint64_t entry_base;
        uint64_t entry_end;

        if (entries[i].type != 1)
            continue;

        entry_base = entries[i].base;

        if (entries[i].length == 0 || entries[i].length > UINT64_MAX - entry_base)
            continue;

        entry_end = entry_base + entries[i].length;

        if (base >= entry_base && requested_end <= entry_end)
            return true;
    }

    return false;
}

static bool uefi_memory_type_usable(uint32_t Type)
{
    return Type == EFI_MEMORY_LOADER_DATA;
}

static bool uefi_is_usable(uintptr_t base, uintptr_t size, const BOOT_INFO *BootInfo)
{
    const uint8_t *Map;
    uint64_t RequestedStart;
    uint64_t RequestedEnd;
    uint64_t Cursor;

    uint64_t MapAddress;
    uint64_t MapSize;

    uint32_t DescriptorSize;
    uint32_t Count;
    uint32_t i;

    if (BootInfo == NULL || size == 0)
        return false;

    if (BootInfo->memory_map_address == 0 || BootInfo->memory_map_size == 0 || BootInfo->memory_descriptor_size < sizeof(UEFI_MEMORY_DESCRIPTOR))
        return false;

    MapAddress = BootInfo->memory_map_address;
    MapSize = BootInfo->memory_map_size;

    DescriptorSize = BootInfo->memory_descriptor_size;
    Count = BootInfo->memory_map_count;

    if (MapAddress > UINT32_MAX || MapSize > PHYSICAL_ADDRESS_LIMIT - MapAddress)
        return false;

    if (DescriptorSize == 0 || MapSize % DescriptorSize != 0 || Count != MapSize / DescriptorSize)
        return false;

    RequestedStart = (uint64_t)base;

    if ((uint64_t)size > UINT64_MAX - RequestedStart)
        return false;

    RequestedEnd = RequestedStart + (uint64_t)size;

    if (RequestedEnd > PHYSICAL_ADDRESS_LIMIT)
        return false;

    Cursor = RequestedStart;

    Map = (const uint8_t *)(uintptr_t)MapAddress;

    for (i = 0; i < Count; ++i)
    {
        const UEFI_MEMORY_DESCRIPTOR *D;

        uint64_t Start;
        uint64_t Pages;
        uint64_t RegionSize;
        uint64_t RegionEnd;

        D = (const UEFI_MEMORY_DESCRIPTOR *)(Map + (uint64_t)i * DescriptorSize);

        Start = D->physical_start;
        Pages = D->number_of_pages;

        if (Pages == 0)
            continue;

        if (Pages > UINT64_MAX / EFI_PAGE_SIZE)
            continue;

        RegionSize = Pages * EFI_PAGE_SIZE;

        if (RegionSize > UINT64_MAX - Start)
            continue;

        RegionEnd = Start + RegionSize;

        if (RegionEnd > PHYSICAL_ADDRESS_LIMIT)
            RegionEnd = PHYSICAL_ADDRESS_LIMIT;

        if (RegionEnd <= Cursor)
            continue;

        if (Start > Cursor)
            return false;

        if (!uefi_memory_type_usable(D->type))
            return false;

        Cursor = RegionEnd;

        if (Cursor >= RequestedEnd)
            return true;
    }

    return false;
}

bool memmap_is_usable(uintptr_t base, uintptr_t size)
{
    BOOT_INFO *BootInfo;

    if (size == 0)
        return false;

    if (boot_info_ptr == 0)
        return e820_is_usable(base, size);

    BootInfo = (BOOT_INFO *)(uintptr_t)boot_info_ptr;

    if (boot_info_ptr == 0)
        return e820_is_usable(base, size);

    BootInfo = (BOOT_INFO *)(uintptr_t)boot_info_ptr;

    if (BootInfo->version != BOOT_INFO_VERSION || BootInfo->size < sizeof(BOOT_INFO))
        return false;

    if (BootInfo->boot_source == BOOT_SOURCE_UEFI)
        return uefi_is_usable(base, size, BootInfo);

    if (BootInfo->boot_source == BOOT_SOURCE_BIOS)
        return e820_is_usable(base, size);

    return false;
}

// only BIOS/E820-specific atm
void memmap_debug_dump(void)
{
    volatile uint16_t *count_ptr = (volatile uint16_t *)RAM_MEMMAP_COUNT;
    volatile E820Entry *entries = (volatile E820Entry *)RAM_MEMMAP_BUFFER;

    uint16_t count = *count_ptr;
    uint16_t i;

    kprintf("E820 count = %u\n", count);

    for (i = 0; i < count; ++i)
    {
        kprintf(
            "E820[%u]: base=%08X%08X len=%08X%08X type=%u\n",
            i,
            (uint32_t)(entries[i].base >> 32),
            (uint32_t)entries[i].base,
            (uint32_t)(entries[i].length >> 32),
            (uint32_t)entries[i].length,
            entries[i].type);
    }
}
