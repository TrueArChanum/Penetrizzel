
// RAM_map.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

// WARNING:
//   This file must mirror ram_map.inc exactly.
//
// Physical RAM layout used by the bootloader and kernel.

#ifndef RAM_MAP_H
#define RAM_MAP_H

/*
NOTE:
Physical address space · 128 MiB RAM needed.
//NOTE: QEMU's documented default guest RAM is 128 MiB when omit "-m"

0–4 MiB · Low memory and kernel
Low-memory structures, VGA area, kernel image and other reserved regions.

4–10 MiB · Active ROM
6 MiB raw ROM, converted in place.

10–16 MiB · ROM backup
6 MiB original ROM for ROM RESET.

16–20 MiB · DMA
4 MiB reserved.

20–24 MiB · Memory Pool
4 MiB between DMA and stack.

24–32 MiB · Stack region
8 MiB reserved for the CPU stack.

32–48 MiB · Heap
16 MiB bump allocator.

48–128 MiB · Audio region
80 MiB reserved; currently about 76.1 MiB in the configured blob size.  TODO decompressed audio blob is a fat elephant 🐘
*/


// ============================================================
// Low memory
// ============================================================

#define RAM_MEMMAP_COUNT       0x00004FF0u          // 19.98 KiB
#define RAM_MEMMAP_BUFFER      0x00005000u          // 20 KiB
#define MEMMAP_ENTRY_SIZE      24

#define RAM_ROM_TEMP           0x00080000u          // 512 KiB
#define RAM_FRAMEBUFFER        0x000A0000u  // VGA framebuffer


// ============================================================
// Kernel
// ============================================================

#define RAM_KERNEL_LOAD        0x00100000ULL        // 1 MiB
#define RAM_KERNEL_MAX_END     0x00400000ULL

// ============================================================
// Loaded ROM
// ============================================================

#define RAM_ROM_BASE           0x00400000u           // 4 MiB
#define RAM_ROM_MAX_SIZE       (6u * 1024u * 1024u)  // 6 MiB

// Reserved range:
//   0x00400000 - 0x00A00000

// Original ROM backup: raw bytes, preserved for ROM RESET.
#define RAM_ROM_BACKUP_BASE     0x00A00000u         // 10-16 MiB
#define RAM_ROM_BACKUP_SIZE     RAM_ROM_MAX_SIZE


// ============================================================
// DMA
// ============================================================

#define RAM_DMA_BASE           0x01000000u          // 16 MiB
#define RAM_DMA_SIZE           0x00400000u          //  4 MiB

// Reserved range:
//   0x01000000 - 0x01400000


// ============================================================
// Reusable page pool
// ============================================================

#define RAM_POOL_BASE  0x01400000u                  // 20 MiB
#define RAM_POOL_SIZE  0x00400000u                  //  4 MiB


// ============================================================
// CPU stack
// ============================================================

#define RAM_STACK_BOTTOM       0x01800000u          // 24 MiB
#define RAM_STACK_TOP          0x02000000u          // 32 MiB
#define RAM_STACK_SIZE         (RAM_STACK_TOP - RAM_STACK_BOTTOM)

// Stack grows downward:
//   0x01800000 - 0x02000000


// ============================================================
// Heap
// ============================================================

#define RAM_HEAP_START         0x02000000u          // 32 MiB
#define RAM_HEAP_SIZE          0x01000000u          // 16 MiB

// Reserved range:
//   0x02000000 - 0x03000000


// ============================================================
// Audio blob
// ============================================================

#define RAM_AUDIO_BASE         0x03000000u          // 48 MiB
#define RAM_AUDIO_MAX_SIZE    (80u * 1024u * 1024u) // 80 MiB

// Reserved range:
//   0x03000000 - 0x08000000
//
// Current blob:
//   ~76 MiB

#define AUDIO_BLOB_SIZE        79838032u            // HACK TODO calculate


//HACK runtime RAM aliases  WARNING: force-include kernel_ram_alias.h into kernel compiler configuration!
#define RAM_HEAP_START_FIXED  0x02000000u
#define RAM_POOL_BASE_FIXED   0x01400000u
#define RAM_ROM_BASE_FIXED    0x00400000u
#define RAM_ROM_BACKUP_FIXED  0x00A00000u
#define RAM_DMA_BASE_FIXED    0x01000000u
#define RAM_AUDIO_BASE_FIXED  0x03000000u


#endif
