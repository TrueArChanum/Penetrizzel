
// vga_palette.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef VGA_PALETTE_H
#define VGA_PALETTE_H

#include <stdint.h>

void vga_palette_set(
    uint8_t index,
    uint8_t red,
    uint8_t green,
    uint8_t blue
);

void vga_palette_copy_rgb(uint8_t *palette_rgb);

#endif
