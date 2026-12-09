
// framebuffer.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

// TODO UEFI:  implementing simd_sse2_gop_present_2x() in NASM, with aligned 128-bit stores and a scalar fallback.

#include "framebuffer.h"
#include "SIMD.h"
#include "cpu.h"
#include "vga_palette.h"
#include "heap.h"


Framebuffer g_framebuffer;

static void vga_crtc_set_start(uint16_t address)
{

    // CRTC index/data ports.

    // Register 0Ch = Start Address High
    // Register 0Dh = Start Address Low
    cpu_out8(0x3D4, 0x0C);
    cpu_out8(0x3D5, (uint8_t)(address >> 8));

    cpu_out8(0x3D4, 0x0D);
    cpu_out8(0x3D5, (uint8_t)(address & 0xFF));
}

//WARNING wastes a lot of CPU cycles!
/*
static void vga_wait_vblank(void)
{
    uint8_t status;

    // Wait until outside vertical retrace.
    do
    {
        status = cpu_in8(0x3DA);
    }
    while (status & 0x08);

    // Wait for the next vertical retrace.
    do
    {
        status = cpu_in8(0x3DA);
    }
    while (!(status & 0x08));
}*/


void framebuffer_init(
    Framebuffer *fb)
{
    if (fb == NULL) return;

    fb->vram = FB_BASE;

    fb->width  = FB_WIDTH;
    fb->height = FB_HEIGHT;
    fb->pitch  = FB_WIDTH;


    // Start with page 0 visible and page 1 hidden.
    fb->display_page = 0;
    fb->draw_page = 1;

    fb->backend = FRAMEBUFFER_MODEX;
    fb->pixel_format = 0;

    // Make sure the CRTC agrees with our state.
    vga_crtc_set_start(FB_CRTC_PAGE(fb->display_page));
}

static void framebuffer_present_gop(Framebuffer *fb, const Surface *surface);

void framebuffer_present(Framebuffer *fb, const Surface *surface)
{
    if (fb == NULL || surface == NULL)    return;
    if (surface->pixels == NULL)          return;

    // UEFI turtle speed implementation 🐢
    if (fb->backend == FRAMEBUFFER_GOP)
    {
        gop_build_palette(fb);   // Synchronize with the current software VGA palette. NOTE: The VGA palette can change at any point e.g. via program selection. I do this on purpose! It is fine.
        framebuffer_present_gop(fb, surface);

        return;
    }

    // BIOS Mode-X implementation 🚀
    if (surface->width != fb->width) return;
    if (surface->height != fb->height) return;

    simd_modex_present(surface, FB_PAGE_OFFSET(fb->draw_page));

    //vga_wait_vblank(); // synch to Monitor Hz WARNING This seems VERY bad for Penetrizzel!

    vga_crtc_set_start(FB_CRTC_PAGE(fb->draw_page));

    uint8_t old_display = fb->display_page;

    fb->display_page = fb->draw_page;
    fb->draw_page = old_display;
}

//BEGIN UEFI
static uint32_t gop_palette[256];

static uint32_t *gop_scanline = NULL;
static uint32_t gop_scanline_capacity = 0;


void gop_build_palette(const Framebuffer *fb)
{
    if (fb == NULL)
        return;

    if (fb->pixel_format != GOP_PIXEL_RGB_RESERVED_8 && fb->pixel_format != GOP_PIXEL_BGR_RESERVED_8)
        return;

    uint8_t rgb[256 * 3];

    vga_palette_copy_rgb(rgb);

    for (uint32_t i = 0; i < 256; ++i)
    {
        uint32_t r = rgb[i * 3 + 0];
        uint32_t g = rgb[i * 3 + 1];
        uint32_t b = rgb[i * 3 + 2];

        if (fb->pixel_format == GOP_PIXEL_RGB_RESERVED_8)
        {
            gop_palette[i] =
                r | (g << 8) | (b << 16);
        }
        else
        {
            gop_palette[i] =
                b | (g << 8) | (r << 16);
        }
    }
}

static void framebuffer_clear_gop(Framebuffer *fb)
{
    if (fb == NULL || fb->vram == NULL)
        return;

    volatile uint32_t *dst = (volatile uint32_t *)fb->vram;

    for (uint32_t y = 0; y < fb->height; ++y)
    {
        volatile uint32_t *row = dst + (uint64_t)y * fb->pitch;

        for (uint32_t x = 0; x < fb->width; ++x)
            row[x] = 0;
    }
}

bool framebuffer_init_gop(Framebuffer *fb, const BOOT_INFO *boot_info)
{
    if (fb == NULL || boot_info == NULL) return false;
    if (!(boot_info->flags & BOOT_FLAG_GOP_AVAILABLE)) return false;
    if (boot_info->framebuffer_address == 0) return false;

    uint32_t width = boot_info->framebuffer_width;
    uint32_t height = boot_info->framebuffer_height;
    uint32_t pitch = boot_info->framebuffer_pitch;

    if (width < FB_WIDTH || height < FB_HEIGHT) return false;
    if (pitch < width || pitch == 0 || height == 0) return false;

    if (boot_info->framebuffer_format != GOP_PIXEL_RGB_RESERVED_8 &&
        boot_info->framebuffer_format != GOP_PIXEL_BGR_RESERVED_8) return false;

    if ((uint64_t)pitch * height > UINT64_MAX / 4ULL) return false;

    uint64_t required_size = (uint64_t)pitch * height * 4ULL;

    if (required_size > boot_info->framebuffer_size) return false;

    uint32_t dst_width = width;
    uint32_t dst_height = height;

    if ((uint64_t)dst_width * 3 > (uint64_t)dst_height * 4)
        dst_width = (uint32_t)((uint64_t)dst_height * 4 / 3);
    else
        dst_height = (uint32_t)((uint64_t)dst_width * 3 / 4);

    if (dst_width == 0 || dst_height == 0)
        return false;

    if (width != 640 || height != 480)
    {
        if (gop_scanline_capacity < dst_width)
        {
            uint32_t *new_scanline =
            kmalloc(dst_width * sizeof(uint32_t));

            if (!new_scanline)
                return false;

            gop_scanline = new_scanline;
            gop_scanline_capacity = dst_width;
        }
    }

    fb->vram = (volatile uint8_t *)(uintptr_t)boot_info->framebuffer_address;
    fb->width = width;
    fb->height = height;
    fb->pitch = pitch;

    fb->display_page = 0;
    fb->draw_page = 0;

    fb->backend = FRAMEBUFFER_GOP;
    fb->pixel_format = boot_info->framebuffer_format;

    gop_build_palette(fb);
    framebuffer_clear_gop(fb);

    return true;
}

// 320x240 to 640x480
static void framebuffer_present_gop_2x(Framebuffer *fb, const Surface *surface)
{
    if (!fb || !surface || !fb->vram || !surface->pixels)
        return;

    if (fb->width != 640 || fb->height != 480)
        return;

    if (surface->width != FB_WIDTH || surface->height != FB_HEIGHT)
        return;

    if (surface->pitch < FB_WIDTH || fb->pitch < 640)
        return;

    volatile uint64_t *dst = (volatile uint64_t *)fb->vram;

    const uint8_t *src = surface->pixels;

    for (uint32_t y = 0; y < FB_HEIGHT; ++y)
    {
        const uint8_t *src_row = src + (uint64_t)y * surface->pitch;

        volatile uint64_t *row0 =
            dst + (uint64_t)(y * 2) * fb->pitch / 2;

        volatile uint64_t *row1 = row0 + fb->pitch / 2;

        for (uint32_t x = 0; x < FB_WIDTH; ++x)
        {
            uint32_t color = gop_palette[src_row[x]];

            uint64_t pair = (uint64_t)color | ((uint64_t)color << 32);

            row0[x] = pair;
            row1[x] = pair;
        }
    }
}

static void framebuffer_present_gop_scaled(Framebuffer *fb, const Surface *surface)
{
    if (!fb || !surface || !fb->vram || !surface->pixels)
        return;

    if (!gop_scanline)
        return;

    if (surface->width != FB_WIDTH || surface->height != FB_HEIGHT)
        return;

    if (surface->pitch < FB_WIDTH || fb->pitch < fb->width)
        return;

    if (fb->width < FB_WIDTH || fb->height < FB_HEIGHT)
        return;

    uint32_t dst_width = fb->width;
    uint32_t dst_height = fb->height;

    if ((uint64_t)dst_width * 3 > (uint64_t)dst_height * 4)
        dst_width = (uint32_t)((uint64_t)dst_height * 4 / 3);
    else
        dst_height = (uint32_t)((uint64_t)dst_width * 3 / 4);

    if (dst_width == 0 || dst_height == 0)
        return;

    if (dst_width > gop_scanline_capacity)
        return;

    const uint32_t offset_x = (fb->width - dst_width) / 2;
    const uint32_t offset_y = (fb->height - dst_height) / 2;

    const uint8_t *src = surface->pixels;
    volatile uint32_t *dst = (volatile uint32_t *)fb->vram;

    uint32_t sy = 0;
    uint32_t previous_sy = UINT32_MAX;
    uint64_t y_error = 0;

    for (uint32_t y = 0; y < dst_height; ++y)
    {
        if (sy != previous_sy)
        {
            const uint8_t *src_row = src + (uint64_t)sy * surface->pitch;

            uint32_t sx = 0;
            uint64_t x_error = 0;

            for (uint32_t x = 0; x < dst_width; ++x)
            {
                gop_scanline[x] = gop_palette[src_row[sx]];

                x_error += FB_WIDTH;

                if (x_error >= dst_width)
                {
                    x_error -= dst_width;
                    ++sx;
                }
            }

            previous_sy = sy;
        }

        volatile uint32_t *dst_row =
        dst + (uint64_t)(offset_y + y) * fb->pitch + offset_x;

        for (uint32_t x = 0; x < dst_width; ++x)
            dst_row[x] = gop_scanline[x];

        y_error += FB_HEIGHT;

        if (y_error >= dst_height)
        {
            y_error -= dst_height;
            ++sy;
        }
    }
}

static void framebuffer_present_gop(Framebuffer *fb, const Surface *surface)
{
    if (!fb || !surface || !fb->vram || !surface->pixels)
        return;

    if (fb->pixel_format != GOP_PIXEL_RGB_RESERVED_8 && fb->pixel_format != GOP_PIXEL_BGR_RESERVED_8)
        return;

    if (surface->width != FB_WIDTH || surface->height != FB_HEIGHT || surface->pitch < FB_WIDTH)
        return;

    if (fb->width == 640 && fb->height == 480)
    {
        if (fb->pitch < 640)
            return;

        if (simd_level() == SIMD_AVX2)
        {
            simd_avx2_gop_present((volatile uint32_t *)fb->vram, surface->pixels, gop_palette, fb->pitch);
            return;
        }

        framebuffer_present_gop_2x(fb, surface);
        return;
    }

    framebuffer_present_gop_scaled(fb, surface);
}
//END UEFI
