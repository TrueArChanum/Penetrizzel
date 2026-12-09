
// renderer.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

/*
                  Surface
                     │
                     ▼
              ┌─────────────┐
              │   Renderer  │
              └──────┬──────┘
                     │
                     ▼
             320 × 240 × 8-bit
                     │
                     ▼
              framebuffer_present
                     │
                     ▼
             simd_modex_present
                     │
                     ▼
              SSE2 Mode-X code
                     │
          ┌──────────┼──────────┐
          ▼          ▼          ▼
       Plane 0    Plane 1    Plane 2/3
          │          │          │
          └──────────┴──────────┘
                     ▼
                  A0000h
*/

#ifndef RENDERER_H
#define RENDERER_H

#include <stdint.h>

//#include "emulator/clownmdemu-core/source/clownmdemu.h" // TODO can be removed
#include "rect.h"
#include "surface.h"

typedef struct
{
    Surface *target;

} Renderer;

// Global Renderer
extern Renderer g_renderer;

void renderer_init(
    Renderer *renderer);

void renderer_set_target(
    Renderer *renderer,
    Surface *surface);

/* unused
// Frame
void renderer_begin(
    Renderer *renderer,
    uint8_t clear_color);

void renderer_end(Renderer *renderer);

// Primitive Drawing
void renderer_putpixel(
    Renderer *renderer,
    uint32_t x,
    uint32_t y,
    uint8_t color);
*/

void renderer_draw_rect(
    Renderer *renderer,
    const Rect *rect);

void renderer_draw_char(
    Renderer *renderer,
    uint32_t x,
    uint32_t y,
    char c,
    uint8_t color);

void renderer_draw_text(
    Renderer *renderer,
    uint32_t x,
    uint32_t y,
    const char *text,
    uint8_t color);

void renderer_draw_hex(
    Renderer *renderer,
    uint32_t x,
    uint32_t y,
    uint32_t value,
    uint8_t color);

void renderer_draw_uint(
    Renderer *renderer,
    uint32_t x,
    uint32_t y,
    uint32_t value,
    uint8_t color);
/*
void renderer_draw_rom_string(  // can be removed
    Renderer *renderer,
    uint32_t x,
    uint32_t y,
    const cc_u16l *rom,
    uint32_t offset,
    uint32_t length,
    uint8_t color);
*/

/* unused...
void renderer_draw_rom_string(
    Renderer *renderer,
    uint32_t x,
    uint32_t y,
    const uint8_t *rom,
    uint32_t offset,
    uint32_t length,
    uint8_t color);

void md_draw_rom_tile(
    const cc_u16l *rom,
    uint32_t rom_offset,
    Surface *surface,
    uint32_t x,
    uint32_t y);
*/

#endif
