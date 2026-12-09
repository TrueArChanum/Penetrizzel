
// kernel_ram_alias.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

// WARNING: force-include kernel_ram_alias.h into kernel compiler configuration!

#include <stdint.h>

uintptr_t g_ram_heap_start      = 0x02000000u;
uintptr_t g_ram_pool_base       = 0x01400000u;
uintptr_t g_ram_rom_base        = 0x00400000u;
uintptr_t g_ram_rom_backup_base = 0x00A00000u;
uintptr_t g_ram_dma_base        = 0x01000000u;
uintptr_t g_ram_audio_base      = 0x03000000u;
