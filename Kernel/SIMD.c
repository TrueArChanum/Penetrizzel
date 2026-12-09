
// SIMD.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "SIMD.h"
#include "cpu.h"
#include "cpuid.h"
#include "framebuffer.h"
#include "kprintf.h"

static SIMD_Level g_level = SIMD_SCALAR;

SIMD_Level simd_level(void)
{
    return g_level;
}

void simd_init(void)
{
    g_level = SIMD_SCALAR;

    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;

    /*
     * --------------------------------------------------------
     * CPUID.0
     * --------------------------------------------------------
     */

    cpuid(
        0,
        &eax,
        &ebx,
        &ecx,
        &edx);

    uint32_t max_basic_leaf = eax;

    if (max_basic_leaf < 1)
    {
        kprintf("SIMD Error 1 !");
        return;
    }


    /*
     * --------------------------------------------------------
     * CPUID.1
     * --------------------------------------------------------
     */

    cpuid(
        1,
        &eax,
        &ebx,
        &ecx,
        &edx);


    /*
     * --------------------------------------------------------
     * SSE2
     * --------------------------------------------------------
     */

    if (edx & (1u << 26))
        g_level = SIMD_SSE2;


    /*
     * --------------------------------------------------------
     * XSAVE
     * --------------------------------------------------------
     */

    if (!(ecx & (1u << 26)))
    {
        kprintf("SIMD Error 2: no XSAVE");
        return;
    }


    /*
     * --------------------------------------------------------
     * OSXSAVE
     *
     * Boot code should have enabled this.
     * --------------------------------------------------------
     */

    if (!(ecx & (1u << 27)))
    {
        kprintf("SIMD Error 3: OSXSAVE not enabled");
        return;
    }


    /*
     * --------------------------------------------------------
     * AVX
     * --------------------------------------------------------
     */

    if (!(ecx & (1u << 28)))
    {
        kprintf("SIMD Error 4: no AVX");
        return;
    }


    /*
     * --------------------------------------------------------
     * XCR0
     * --------------------------------------------------------
     */

    uint64_t xcr0 = cpu_xgetbv(0);

    if ((xcr0 & 0x6u) != 0x6u)
    {
        kprintf("SIMD Error 5: XMM/YMM disabled");
        return;
    }


    /*
     * --------------------------------------------------------
     * AVX2
     *
     * CPUID.7.0:EBX[5]
     * --------------------------------------------------------
     */

    if (max_basic_leaf < 7)
    {
        kprintf("SIMD Error 6: no CPUID leaf 7");
        return;
    }

    cpuidex(
        7,
        0,
        &eax,
        &ebx,
        &ecx,
        &edx);

    if (ebx & (1u << 5))
    {
        g_level = SIMD_AVX2;
        kprintf("SIMD: AVX2\n");    // TODO
    }
}

static int simd_use_scalar_for_small(size_t bytes)
{
    if (g_level == SIMD_AVX2) return bytes < 32u;
    if (g_level == SIMD_SSE2) return bytes < 16u;
    return 1;
}

int simd_available(void)
{
    return g_level >= SIMD_SSE;
}


void simd_memset8(
    uint8_t *dst,
    uint8_t value,
    size_t count)
{

    if (simd_use_scalar_for_small(count))
    {
        while (count--) *dst++ = value;
        return;
    }

    if (g_level == SIMD_AVX2)
    {
        simd_avx2_memset8(
            dst,
            value,
            count);

        return;
    }

    if (g_level == SIMD_SSE2)
    {
        simd_sse2_memset8(
            dst,
            value,
            count);

        return;
    }

    while (count--)
    {
        *dst++ = value;
    }
}


void simd_memcpy(
    void *dst_,
    const void *src_,
    size_t bytes)
{

    if (simd_use_scalar_for_small(bytes))
    {
        uint8_t *dst = (uint8_t *)dst_;
        const uint8_t *src = (const uint8_t *)src_;
        while (bytes--) *dst++ = *src++;
        return;
    }

    if (g_level == SIMD_AVX2)
    {
        simd_avx2_memcpy(
            dst_,
            src_,
            bytes);

        return;
    }

    if (g_level == SIMD_SSE2)
    {
        simd_sse2_memcpy(
            dst_,
            src_,
            bytes);

        return;
    }

    uint8_t *dst = (uint8_t *)dst_;
    const uint8_t *src = (const uint8_t *)src_;

    while (bytes--)
    {
        *dst++ = *src++;
    }
}


void simd_blit8(
    uint8_t *dst,
    const uint8_t *src,
    size_t pixels)
{

    if (simd_use_scalar_for_small(pixels))
    {
        while (pixels--) *dst++ = *src++;
        return;
    }

    if (g_level == SIMD_AVX2)
    {
        simd_avx2_blit8(
            dst,
            src,
            pixels);

        return;
    }

    if (g_level == SIMD_SSE2)
    {
        simd_sse2_blit8(
            dst,
            src,
            pixels);

        return;
    }

    while (pixels--)
    {
        *dst++ = *src++;
    }
}

// used for Mega Drive sprites; tile layers with transparent color index; fonts...
void simd_blit8_key(
    uint8_t *dst,
    const uint8_t *src,
    uint8_t transparent,
    size_t pixels)
{

    if (simd_use_scalar_for_small(pixels))
    {
        while (pixels--)
        {
            if (*src != transparent) *dst = *src;
            ++src;
            ++dst;
        }
        return;
    }

    if (g_level == SIMD_AVX2)
    {
        simd_avx2_blit8_key(
            dst,
            src,
            transparent,
            pixels);

        return;
    }

    if (g_level == SIMD_SSE2)
    {
        simd_sse2_blit8_key(
            dst,
            src,
            transparent,
            pixels);

        return;
    }

    while (pixels--)
    {
        if (*src != transparent)
            *dst = *src;

        ++src;
        ++dst;
    }
}

void simd_fill_scanline(
    uint8_t *dst,
    uint8_t color,
    size_t pixels)
{
    simd_memset8(
        dst,
        color,
        pixels);
}

void simd_palette_expand(
    uint32_t *dst,
    const uint8_t *indices,
    const uint32_t *palette,
    size_t pixels)
{
    while (pixels--)
    {
        *dst++ = palette[*indices++];
    }
}



//BEGIN MODE-X

extern uint8_t modex_planar_buffer[MODEX_BUFFER_SIZE]; // inside SIMD_SSE2.asm

static void modex_present_scalar(
    const uint8_t *src,
    uint32_t vram_offset)
{
    uint8_t *p0 = modex_planar_buffer + MODEX_PLANE_SIZE * 0;
    uint8_t *p1 = modex_planar_buffer + MODEX_PLANE_SIZE * 1;
    uint8_t *p2 = modex_planar_buffer + MODEX_PLANE_SIZE * 2;
    uint8_t *p3 = modex_planar_buffer + MODEX_PLANE_SIZE * 3;

    // --------------------------------------------------------
    // Linear -> planar conversion.
    // Every group of four source pixels becomes:
    //    P0: pixel 0
    //    P1: pixel 1
    //    P2: pixel 2
    //    P3: pixel 3
    // 320 pixels / 4 = 80 bytes per plane per scanline.
    // --------------------------------------------------------

    for (uint32_t y = 0; y < MODEX_HEIGHT; ++y)
    {
        const uint8_t *row = src + y * MODEX_WIDTH;

        uint32_t offset = y * 80;

        for (uint32_t x = 0; x < MODEX_WIDTH; x += 4)
        {
            uint32_t dst = offset + (x >> 2);

            p0[dst] = row[x + 0];
            p1[dst] = row[x + 1];
            p2[dst] = row[x + 2];
            p3[dst] = row[x + 3];
        }
    }

    // --------------------------------------------------------
    // VGA VRAM.
    // --------------------------------------------------------
    uint8_t *vram = (uint8_t *)(uintptr_t)(0xA0000u + vram_offset);

    // --------------------------------------------------------
    // Plane 0
    // Sequencer index 02h = Map Mask
    // value 01h = plane 0
    // --------------------------------------------------------
    cpu_out8(0x03C4, 0x02);
    cpu_out8(0x03C5, 0x01);

    for (uint32_t i = 0; i < MODEX_PLANE_SIZE; ++i) vram[i] = p0[i];


    // Plane 1
    cpu_out8(0x03C4, 0x02);
    cpu_out8(0x03C5, 0x02);

    for (uint32_t i = 0; i < MODEX_PLANE_SIZE; ++i) vram[i] = p1[i];


    // Plane 2
    cpu_out8(0x03C4, 0x02);
    cpu_out8(0x03C5, 0x04);

    for (uint32_t i = 0; i < MODEX_PLANE_SIZE; ++i) vram[i] = p2[i];


    // Plane 3
    cpu_out8(0x03C4, 0x02);
    cpu_out8(0x03C5, 0x08);

    for (uint32_t i = 0; i < MODEX_PLANE_SIZE; ++i) vram[i] = p3[i];

    // Restore all planes enabled.
    cpu_out8(0x03C4, 0x02);
    cpu_out8(0x03C5, 0x0F);
}

void simd_modex_present(const Surface *surface, uint32_t vram_offset)
{
    if (surface == NULL)                return;
    if (surface->pixels == NULL)        return;
    if (surface->width != FB_WIDTH)     return;
    if (surface->height != FB_HEIGHT)   return;
    if (surface->pitch != FB_WIDTH)     return;


    if (g_level == SIMD_AVX2)
    {
        simd_avx2_modex_present(surface->pixels, vram_offset);  // 🚀
        return;
    }

    if (g_level == SIMD_SSE2)
    {
        simd_sse2_modex_present(surface->pixels, vram_offset);  // 🚙
        return;
    }

    modex_present_scalar(surface->pixels, vram_offset);         // 🐢

}
