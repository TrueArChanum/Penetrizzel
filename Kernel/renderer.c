
// renderer.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "renderer.h"

#include "SIMD.h"
#include "font.h"

Renderer g_renderer;

void renderer_init(
    Renderer *renderer)
{
    if (renderer == NULL)
        return;

    renderer->target = NULL;
}

void renderer_set_target(
    Renderer *renderer,
    Surface *surface)
{
    if (renderer == NULL)
        return;

    renderer->target = surface;
}

/* not used at all?
void renderer_begin(
    Renderer *renderer,
    uint8_t clear_color)
{
    if (renderer == NULL)
        return;

    if (renderer->target == NULL)
        return;

    surface_clear(
        renderer->target,
        clear_color);
}

void renderer_end(Renderer *renderer)
{
    (void)renderer;


}

void renderer_putpixel(
    Renderer *renderer,
    uint32_t x,
    uint32_t y,
    uint8_t color)
{
    if (renderer == NULL)
        return;

    if (renderer->target == NULL)
        return;

    surface_putpixel(
        renderer->target,
        x,
        y,
        color);
}
*/


void renderer_draw_rect(
    Renderer *renderer,
    const Rect *rect)
{
    if (renderer == NULL)   return;
    if (renderer->target == NULL)   return;
    if (rect == NULL)   return;

    Surface *surface = renderer->target;

    // Completely outside the surface.
    if (rect->x >= surface->width)  return;

    if (rect->y >= surface->height) return;

    // Clip width against the right edge.
    // Because x < width here, this subtraction is safe.
    uint32_t width = rect->width;

    uint32_t max_width = surface->width - rect->x;

    if (width > max_width)  width = max_width;

    // Clip height against the bottom edge.
    // Because y < height here, this subtraction is safe.
    uint32_t height = rect->height;

    uint32_t max_height = surface->height - rect->y;

    if (height > max_height)    height = max_height;

    if (width == 0)     return;
    if (height == 0)    return;

    // Draw clipped rectangle.
    for (uint32_t y = 0; y < height; ++y)
    {
        uint8_t *row =  surface->pixels + (rect->y + y) * surface->pitch;

        uint8_t *dst = row + rect->x;

        simd_fill_scanline(
            dst,
            rect->color,
            width);
    }
}

void renderer_draw_char(
    Renderer *renderer,
    uint32_t x,
    uint32_t y,
    char c,
    uint8_t color)
{
    if (renderer == NULL)
        return;

    if (renderer->target == NULL)
        return;

    if ((unsigned char)c < FONT_FIRST_CHAR)
        return;

    if ((unsigned char)c > FONT_LAST_CHAR)
        return;

    const uint8_t *glyph =
    &font_table[(c - FONT_FIRST_CHAR) * 8];

    for (uint32_t row = 0; row < 8; ++row)
    {
        uint8_t bits = glyph[row];

        for (uint32_t col = 0; col < 8; ++col)
        {
            if (bits & 0x80)
            {
                surface_putpixel(
                    renderer->target,
                    x + col,
                    y + row,
                    color);
            }

            bits <<= 1;
        }
    }
}

void renderer_draw_text(
    Renderer *renderer,
    uint32_t x,
    uint32_t y,
    const char *text,
    uint8_t color)
{
    if (renderer == NULL)
        return;

    if (text == NULL)
        return;

    while (*text)
    {
        renderer_draw_char(
            renderer,
            x,
            y,
            *text++,
            color);

        x += 8;
    }
}

void renderer_draw_hex(
    Renderer *renderer,
    uint32_t x,
    uint32_t y,
    uint32_t value,
    uint8_t color)
{
    char text[9];

    for (int i = 0; i < 8; ++i)
    {
        uint8_t digit =
        (value >> ((7 - i) * 4)) & 0xF;

        if (digit < 10)
        {
            text[i] = '0' + digit;
        }
        else
        {
            text[i] = 'A' + (digit - 10);
        }
    }

    text[8] = '\0';

    renderer_draw_text(
        renderer,
        x,
        y,
        text,
        color);
}

void renderer_draw_uint(
    Renderer *renderer,
    uint32_t x,
    uint32_t y,
    uint32_t value,
    uint8_t color)
{
    char buffer[10];
    uint32_t i = 0;

    if (value == 0)
    {
        renderer_draw_char(
            renderer,
            x,
            y,
            '0',
            color);

        return;
    }

    while (value != 0)
    {
        buffer[i++] =
            '0' + (value % 10);

        value /= 10;
    }

    while (i > 0)
    {
        renderer_draw_char(
            renderer,
            x,
            y,
            buffer[--i],
            color);

        x += 8;
    }
}

/* -------------------------------------------------------------------------- */
/* unused...
// NOTE: ROM is stored as big-endian bytes; cc_u16l is little-endian on x86.
static inline uint8_t md_rom_read8(const cc_u16l *rom, uint32_t address)
{
    cc_u16l word = rom[address >> 1];

    if (address & 1)
        return (uint8_t)(word >> 8);

    return (uint8_t)word;
}

void md_draw_rom_tile(
    const cc_u16l *rom,
    uint32_t rom_offset,
    Surface *surface,
    uint32_t x,
    uint32_t y)
{
    for (uint32_t py = 0; py < 8; py++)
    {
        uint8_t plane0 = md_rom_read8(rom, rom_offset + py * 2 + 0);
        uint8_t plane1 = md_rom_read8(rom, rom_offset + py * 2 + 1);

        uint8_t plane2 = md_rom_read8(rom, rom_offset + 16 + py * 2 + 0);
        uint8_t plane3 = md_rom_read8(rom, rom_offset + 16 + py * 2 + 1);

        for (uint32_t px = 0; px < 8; px++)
        {
            uint8_t bit = 7 - px;

            uint8_t color =
            (((plane0 >> bit) & 1) << 0) |
            (((plane1 >> bit) & 1) << 1) |
            (((plane2 >> bit) & 1) << 2) |
            (((plane3 >> bit) & 1) << 3);

            surface_putpixel(surface, x + px, y + py, color);
        }
    }
}

void renderer_draw_rom_string(
    Renderer *renderer,
    uint32_t x,
    uint32_t y,
    const cc_u16l *rom,
    uint32_t offset,
    uint32_t length,
    uint8_t color)
{
    char buffer[64];

    if (length >= sizeof(buffer))
        length = sizeof(buffer) - 1;

    for (uint32_t i = 0; i < length; ++i)
        buffer[i] = (char)md_rom_read8(rom, offset + i);

    buffer[length] = '\0';

    renderer_draw_text(
        renderer,
        x,
        y,
        buffer,
        color);
}
*/
