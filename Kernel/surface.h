
// surface.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef SURFACE_H
#define SURFACE_H

#include <stdint.h>
#include <stddef.h>

// Surface
typedef struct
{
    uint8_t *pixels;

    uint32_t width;
    uint32_t height;

    // Number of bytes between successive scanlines.
    uint32_t pitch; // pitch = width

} Surface;

// Initialization
void surface_init(
    Surface *surface,
    uint8_t *pixels,
    uint32_t width,
    uint32_t height
);

// Utility
void surface_clear(
    Surface *surface,
    uint8_t color
);

void surface_clear_rect(
    Surface *surface,
    uint32_t x,
    uint32_t y,
    uint32_t width,
    uint32_t height,
    uint8_t color);

// Pixel Access
void surface_putpixel(
    Surface *surface,
    uint32_t x,
    uint32_t y,
    uint8_t color
);

uint8_t surface_getpixel(
    const Surface *surface,
    uint32_t x,
    uint32_t y
);

void surface_blit_opaque(
    const Surface *src,
    Surface *dst,
    uint32_t src_x,
    uint32_t src_y,
    uint32_t width,
    uint32_t height,
    uint32_t dst_x,
    uint32_t dst_y);

#endif
