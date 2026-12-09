
// surface.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "surface.h"
#include "SIMD.h"

void surface_init(
    Surface *surface,
    uint8_t *pixels,
    uint32_t width,
    uint32_t height)
{
    if (surface == NULL)
        return;

    surface->pixels = pixels;

    surface->width  = width;
    surface->height = height;

    // 8-bit indexed pixels
    surface->pitch = width;
}

void surface_clear(
    Surface *surface,
    uint8_t color)
{
    if (surface == NULL)
        return;

    if (surface->pixels == NULL)
        return;


    uint32_t count =
    surface->pitch * surface->height;


    simd_memset8(
        surface->pixels,
        color,
        count);
}

void surface_clear_rect(
    Surface *surface,
    uint32_t x,
    uint32_t y,
    uint32_t width,
    uint32_t height,
    uint8_t color)
{
    if (surface == NULL)
        return;

    if (surface->pixels == NULL)
        return;

    if (x >= surface->width)
        return;

    if (y >= surface->height)
        return;

    // Clip rectangle to surface.
    if (x + width > surface->width)
        width = surface->width - x;

    if (y + height > surface->height)
        height = surface->height - y;

    for (uint32_t row = 0; row < height; ++row)
    {
        uint8_t *dst =
            surface->pixels +
            (y + row) * surface->pitch +
            x;

        simd_memset8(
            dst,
            color,
            width);
    }
}

// generic random pixel operation (scalar) for renderer_draw_char()
void surface_putpixel(
    Surface *surface,
    uint32_t x,
    uint32_t y,
    uint8_t color)
{
    if (surface == NULL)
        return;

    if (surface->pixels == NULL)
        return;

    if (x >= surface->width)
        return;

    if (y >= surface->height)
        return;

    surface->pixels[
        y * surface->pitch + x
    ] = color;
}

// for the Chess Board Cache
void surface_blit_opaque(
    const Surface *src,
    Surface *dst,
    uint32_t src_x,
    uint32_t src_y,
    uint32_t width,
    uint32_t height,
    uint32_t dst_x,
    uint32_t dst_y)
{
    if (!src || !dst)
        return;

    if (!src->pixels || !dst->pixels)
        return;

    for (uint32_t row = 0; row < height; ++row)
    {
        const uint8_t *s =
            src->pixels +
            (src_y + row) * src->pitch +
            src_x;

        uint8_t *d =
            dst->pixels +
            (dst_y + row) * dst->pitch +
            dst_x;

        simd_memcpy(
            d,
            s,
            width
        );
    }
}


/* unused...
uint8_t surface_getpixel(
    const Surface *surface,
    uint32_t x,
    uint32_t y)
{
    if (surface == NULL)
        return 0;

    if (surface->pixels == NULL)
        return 0;

    if (x >= surface->width)
        return 0;

    if (y >= surface->height)
        return 0;

    return surface->pixels[
        y * surface->pitch + x
    ];
}
*/
