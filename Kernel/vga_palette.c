
// vga_palette.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "vga_palette.h"
#include "../cpu.h"

/*
 * VGA palette ownership
 *
 *   0..63     ClownMDEmu / Mega Drive CRAM
 *  64..73     Console
 *  74..85     Hyperwurm
 *  86..96     Starfield / camera
 *  97..207    Chess (111 colors)
 * 208..231    ArChanum avatar
 * 232..255    Clownacy avatar
 */

#define VGA_DAC_WRITE_INDEX 0x3C8
#define VGA_DAC_DATA        0x3C9

static uint8_t vga_palette[256 * 3];

void vga_palette_set(
    uint8_t index,
    uint8_t red,
    uint8_t green,
    uint8_t blue)
{
    uint32_t offset;
    uint8_t r;
    uint8_t g;
    uint8_t b;

    r = red & 0x3F;
    g = green & 0x3F;
    b = blue & 0x3F;

    offset = (uint32_t)index * 3u;
    vga_palette[offset + 0u] = r;
    vga_palette[offset + 1u] = g;
    vga_palette[offset + 2u] = b;

    cpu_out8(VGA_DAC_WRITE_INDEX, index);
    cpu_out8(VGA_DAC_DATA, r);
    cpu_out8(VGA_DAC_DATA, g);
    cpu_out8(VGA_DAC_DATA, b);
}

void vga_palette_copy_rgb(uint8_t *palette_rgb)
{
    uint32_t i;

    if (palette_rgb == 0)
        return;

    for (i = 0; i < 256u; ++i)
    {
        uint8_t r;
        uint8_t g;
        uint8_t b;
        uint32_t offset;

        offset = i * 3u;
        r = vga_palette[offset + 0u];
        g = vga_palette[offset + 1u];
        b = vga_palette[offset + 2u];

        palette_rgb[offset + 0u] =
        (uint8_t)((r << 2) | (r >> 4));
        palette_rgb[offset + 1u] =
        (uint8_t)((g << 2) | (g >> 4));
        palette_rgb[offset + 2u] =
        (uint8_t)((b << 2) | (b >> 4));
    }
}


/*
TODO Change the VGA palette between scenes:

For example:

Console screen
    ↓
load Console palette
    ↓
render Console

switch to Chess
    ↓
load Chess palette
    ↓
render Chess

switch to Wurm
    ↓
load Wurm palette
    ↓
render Wurm

Then Chess could have:

0..255 = Chess palette
*/
