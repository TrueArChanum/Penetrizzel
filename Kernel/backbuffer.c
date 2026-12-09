
// backbuffer.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include <stdint.h>
#include <stddef.h>

#include "backbuffer.h"

Surface g_backbuffer;

void backbuffer_init(uint8_t *pixels, uint32_t width, uint32_t height)
{
    surface_init(&g_backbuffer, pixels, width, height);
}

void clear_back_buffer(uint8_t color)
{
    surface_clear(&g_backbuffer, color);
}

void clear_back_buffer_rect(
    uint32_t x,
    uint32_t y,
    uint32_t width,
    uint32_t height,
    uint8_t color)
{
    surface_clear_rect(
        &g_backbuffer,
        x,
        y,
        width,
        height,
        color);
}

uint8_t *backbuffer_pixel_ptr(
    uint32_t x,
    uint32_t y)
{
    if (g_backbuffer.pixels == NULL)
        return NULL;

    if (x >= g_backbuffer.width)
        return NULL;

    if (y >= g_backbuffer.height)
        return NULL;

    return g_backbuffer.pixels +
    (y * g_backbuffer.pitch) +
    x;
}
