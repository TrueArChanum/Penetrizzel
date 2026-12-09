
// SIMD.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef SIMD_H
#define SIMD_H

#include <stddef.h>
#include <stdint.h>
#include "surface.h"

#define MODEX_WIDTH       FB_WIDTH
#define MODEX_HEIGHT      FB_HEIGHT

#define MODEX_BUFFER_SIZE 76800 // similar to modex_planar_buffer in SIMD_SSE2.asm
#define MODEX_PLANE_SIZE  MODEX_BUFFER_SIZE / 4     // Plane 0 to 3

// CPU_ID.asm & cpuid.h & .c
typedef enum
{
    SIMD_NONE = 0,
    SIMD_SCALAR,
    SIMD_SSE,
    SIMD_SSE2,
    SIMD_AVX2

} SIMD_Level;


// Initialize SIMD subsystem.
void simd_init(void);

// Query selected backend.
SIMD_Level simd_level(void);

// Returns non-zero if SIMD acceleration is active.
int simd_available(void);

// High-level SIMD API
void simd_memset8(
    uint8_t *dst,
    uint8_t value,
    size_t count);

void simd_memcpy(
    void *dst,
    const void *src,
    size_t bytes);

void simd_blit8(
    uint8_t *dst,
    const uint8_t *src,
    size_t pixels);

void simd_blit8_key(
    uint8_t *dst,
    const uint8_t *src,
    uint8_t transparent,
    size_t pixels);

void simd_fill_scanline(
    uint8_t *dst,
    uint8_t color,
    size_t pixels);

void simd_palette_expand(
    uint32_t *dst,
    const uint8_t *indices,
    const uint32_t *palette,
    size_t pixels);


// AVX2 backend (implemented in SIMD_AVX2.asm)
void simd_avx2_memset8(
    uint8_t *dst,
    uint8_t value,
    size_t count);

void simd_avx2_memcpy(
    void *dst,
    const void *src,
    size_t bytes);

void simd_avx2_blit8(
    uint8_t *dst,
    const uint8_t *src,
    size_t pixels);

void simd_avx2_blit8_key(
    uint8_t *dst,
    const uint8_t *src,
    uint8_t transparent,
    size_t pixels);

void simd_avx2_palette_expand(
    uint32_t *dst,
    const uint8_t *indices,
    const uint32_t *palette,
    size_t pixels);

// GOP 💩
void simd_avx2_gop_present(
    volatile uint32_t *dst,
    const uint8_t *src,
    const uint32_t *palette,
    uint32_t pitch);


// SSE2 backend (implemented in SIMD_SSE2.asm)
void simd_sse2_memset8(
    uint8_t *dst,
    uint8_t value,
    size_t count);

void simd_sse2_memcpy(
    void *dst,
    const void *src,
    size_t bytes);

void simd_sse2_blit8(
    uint8_t *dst,
    const uint8_t *src,
    size_t pixels);

void simd_sse2_blit8_key(
    uint8_t *dst,
    const uint8_t *src,
    uint8_t transparent,
    size_t pixels);

// MODE-X STUFF
void simd_avx2_modex_present(
    const uint8_t *src,
    uint32_t vram_offset);

void simd_sse2_modex_present(
    const uint8_t *src,
    uint32_t vram_offset);

void simd_modex_present(
    const Surface *surface,
    uint32_t vram_offset);

void simd_vga_modex_enable_all_planes(void);

#endif

