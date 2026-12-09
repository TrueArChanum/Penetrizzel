
// kernel_ram_alias.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef KERNEL_RAM_ALIAS_H
#define KERNEL_RAM_ALIAS_H

#include "RAM_map.h"
#include <stdint.h>

// Runtime addresses, initially set to BIOS defaults.
// Defined exactly once in kernel_ram_alias.c.

extern uintptr_t g_ram_heap_start;
extern uintptr_t g_ram_pool_base;
extern uintptr_t g_ram_rom_base;
extern uintptr_t g_ram_rom_backup_base;
extern uintptr_t g_ram_dma_base;
extern uintptr_t g_ram_audio_base;

// Replace fixed addresses with runtime aliases.

#undef RAM_HEAP_START
#undef RAM_POOL_BASE
#undef RAM_ROM_BASE
#undef RAM_ROM_BACKUP_BASE
#undef RAM_DMA_BASE
#undef RAM_AUDIO_BASE

#define RAM_HEAP_START       (g_ram_heap_start)
#define RAM_POOL_BASE        (g_ram_pool_base)
#define RAM_ROM_BASE         (g_ram_rom_base)
#define RAM_ROM_BACKUP_BASE  (g_ram_rom_backup_base)
#define RAM_DMA_BASE         (g_ram_dma_base)
#define RAM_AUDIO_BASE       (g_ram_audio_base)

#endif
