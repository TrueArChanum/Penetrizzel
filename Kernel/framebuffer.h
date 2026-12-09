
// framebuffer.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef FRAMEBUFFER_H
#define FRAMEBUFFER_H

#include <stdint.h>
#include <stdbool.h>

#include "UEFI/BOOT_INFO.h"
#include "surface.h"
#include "RAM_map.h"

#define FB_BASE ((volatile uint8_t *)RAM_FRAMEBUFFER)

enum
{
    FB_WIDTH  = 320,
    FB_HEIGHT = 240,

    FB_SIZE = FB_WIDTH * FB_HEIGHT,

    FB_VGA_PITCH = FB_WIDTH / 4,

    FB_VGA_PLANE_SIZE =
    FB_VGA_PITCH * FB_HEIGHT,

    FB_PAGE_BYTES =
    FB_VGA_PLANE_SIZE,

    FB_PAGE_COUNT = 2
};

#define FB_PAGE_OFFSET(page) ((uint32_t)(page) * FB_PAGE_BYTES)
#define FB_CRTC_PAGE(page) ((uint16_t)(page) * FB_PAGE_BYTES)

//BEGIN UEFI
typedef enum
{
    FRAMEBUFFER_MODEX = 0,
    FRAMEBUFFER_GOP   = 1

} FramebufferBackend;
//END UEFI

typedef struct
{
    volatile uint8_t *vram;

    uint32_t width;
    uint32_t height;
    uint32_t pitch;

    uint8_t display_page;
    uint8_t draw_page;

    FramebufferBackend backend;

    uint32_t pixel_format;

} Framebuffer;

extern Framebuffer g_framebuffer;

void framebuffer_init(Framebuffer *fb);

void framebuffer_present(Framebuffer *fb, const Surface *surface);

bool framebuffer_init_gop(Framebuffer *fb, const BOOT_INFO *boot_info);

void gop_build_palette(const Framebuffer *fb);

#endif
