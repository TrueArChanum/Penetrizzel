
// VGA_MTRR.h       Memory type range register

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef VGA_MTRR_H
#define VGA_MTRR_H

#include <stdbool.h>

/*
Two separate buffers:

1. System RAM -> backbuffer

Allocated by kmalloc(FB_SIZE)

renderer draws pixels, text, and UI here.

Normal write-back (WB) caching is desirable.

CPU reads and writes are fast.

2. VGA memory -> Mode X

Physical address 0xA0000 onward

presenter copies the finished image here.

The VGA hardware reads this memory to generate the display.

Write-combining (WC) may improve the CPU's writes to this region. 🎲 4+ Chance.

Attempt to enable write-combining for the first 64 KiB of the legacy VGA aperture (0xA0000-0xAFFFF).

*/
bool vga_mtrr_init(void);

// Returns whether WC was successfully enabled by this module.
bool vga_mtrr_is_enabled(void);

// Restore the original MTRR configuration saved by init.
bool vga_mtrr_restore(void);

#endif
