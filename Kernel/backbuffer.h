
// backbuffer.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef BACKBUFFER_H
#define BACKBUFFER_H

#include <stdint.h>
#include "surface.h"

extern Surface g_backbuffer;

// Initializes the backbuffer surface using the supplied pixel memory.
// The caller owns the memory (typically allocated with kmalloc()).
void backbuffer_init(uint8_t *pixels, uint32_t width, uint32_t height);

void clear_back_buffer(uint8_t color);

void clear_back_buffer_rect(
    uint32_t x,
    uint32_t y,
    uint32_t width,
    uint32_t height,
    uint8_t color);

uint8_t *backbuffer_pixel_ptr(
    uint32_t x,
    uint32_t y
);

#endif
