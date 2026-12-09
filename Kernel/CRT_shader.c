
// CRT_shader.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "CRT_shader.h"

#include "framebuffer.h"  // IWYU pragma: keep
#include "libc_compat.h"  // IWYU pragma: keep
#include "SIMD.h"
#include "pool.h"

CRTShader g_crt;

static uint8_t *crt_work_memory;
static uint32_t *crt_source_map;

static uint16_t crt_scanline_mul[CRT_HEIGHT];
static uint8_t crt_mask_r[CRT_WIDTH];
static uint8_t crt_mask_g[CRT_WIDTH];
static uint8_t crt_mask_b[CRT_WIDTH];
static uint16_t crt_gamma_fast_r[256];
static uint16_t crt_gamma_fast_g[256];
static uint16_t crt_gamma_fast_b[256];
static uint16_t crt_beam[CRT_HEIGHT];
static uint32_t crt_palette_rgb[256];

static uint8_t *crt_vignette_mul;
static uint8_t *crt_glass_mul;

// Exact integer fast-path tables/helpers for the per-pixel stage.
static uint16_t crt_bloom_lut[1276];

static uint32_t crt_noise_x[CRT_WIDTH];
static uint32_t crt_noise_y[CRT_HEIGHT];


#define CRT_BEAM_LUT_SIZE 1024u
#define CRT_BEAM_LUT_MAX_EXP 8.0f

static uint16_t crt_beam_exp_lut[CRT_BEAM_LUT_SIZE];


#define CRT_PERSISTENCE_ROW_COUNT 641u
#define CRT_PERSISTENCE_ROW_STRIDE 9u
#define CRT_PERSISTENCE_ROW_WIDTH 641u
#define CRT_PERSISTENCE_STORAGE_SIZE ((CRT_PERSISTENCE_ROW_COUNT - 1u) * CRT_PERSISTENCE_ROW_STRIDE + CRT_PERSISTENCE_ROW_WIDTH)

static uint16_t *crt_persistence_memory;
static uint16_t *crt_persistence_rows[CRT_PERSISTENCE_ROW_COUNT];


#if CRT_SHADER_ENABLE
static const float crt_pi = 3.14159265358979323846f;
static const float crt_ln2 = 0.69314718055994530942f;
#endif

static inline float crt_maxf(float a, float b)
{
    return a > b ? a : b;
}

static inline float crt_absf(float x)
{
    return x < 0.0f ? -x : x;
}

static inline float crt_clamp01f(float x)
{
    if (x < 0.0f)
        return 0.0f;

    if (x > 1.0f)
        return 1.0f;

    return x;
}

#if CRT_SHADER_ENABLE
static inline float crt_smoothstepf(float edge0, float edge1, float x)
{
    float t;

    if (edge0 == edge1)
        return x < edge0 ? 0.0f : 1.0f;

    t = (x - edge0) / (edge1 - edge0);
    t = crt_clamp01f(t);

    return t * t * (3.0f - 2.0f * t);
}

static inline float crt_fractf(float x)
{
    int32_t i;

    i = (int32_t)x;

    if ((float)i > x)
        --i;

    return x - (float)i;
}

static float crt_exp(float x)
{
    int n;
    int i;
    float r;
    float term;
    float sum;
    float scale;

    if (x <= -20.0f)
        return 0.0f;

    if (x >= 20.0f)
        x = 20.0f;

    n = (int)(x / crt_ln2);

    if ((float)n * crt_ln2 > x)
        --n;

    r = x - (float)n * crt_ln2;
    term = 1.0f;
    sum = 1.0f;

    for (i = 1; i <= 10; ++i)
    {
        term *= r / (float)i;
        sum += term;
    }

    scale = 1.0f;

    if (n > 0)
    {
        for (i = 0; i < n; ++i)
            scale *= 2.0f;
    }
    else if (n < 0)
    {
        for (i = 0; i > n; --i)
            scale *= 0.5f;
    }

    return sum * scale;
}

static float crt_log(float x)
{
    int k;
    int i;
    float z;
    float z2;
    float term;
    float sum;

    if (x <= 0.0f)
        return -20.0f;

    k = 0;

    while (x >= 2.0f)
    {
        x *= 0.5f;
        ++k;
    }

    while (x < 1.0f)
    {
        x *= 2.0f;
        --k;
    }

    z = (x - 1.0f) / (x + 1.0f);
    z2 = z * z;
    term = z;
    sum = z;

    for (i = 3; i <= 15; i += 2)
    {
        term *= z2;
        sum += term / (float)i;
    }

    return 2.0f * sum + (float)k * crt_ln2;
}

static float crt_pow_118(float x)
{
    if (x <= 0.0f)
        return 0.0f;

    return crt_exp(1.18f * crt_log(x));
}

static uint16_t crt_gamma_value(float x)
{
    float value;

    if (x <= 0.0f)
        return 0;

    value = crt_pow_118(x);

    if (value >= 2.5f)
        return 640;

    return (uint16_t)(value * 256.0f + 0.5f);
}

#endif // CRT_SHADER_ENABLE

static uint8_t crt_quantize(uint16_t r, uint16_t g, uint16_t b)
{
    uint32_t ri;
    uint32_t gi;
    uint32_t bi;
    uint32_t index;

    if (r > 255u)
        r = 255u;

    if (g > 255u)
        g = 255u;

    if (b > 255u)
        b = 255u;

    ri = r >> 5;
    gi = g >> 5;
    bi = b >> 5;

    if (ri > 7u)
        ri = 7u;

    if (gi > 7u)
        gi = 7u;

    if (bi > 7u)
        bi = 7u;

    index = ri | (gi << 3) | (bi << 6);

    return g_crt.quantize_lut[index];
}

static inline uint8_t crt_quantize_fast(uint16_t r, uint16_t g, uint16_t b)
{   // Normal CRT path clamps all three channels immediately before this call, so avoid three redundant clamps and the associated branches.
    return g_crt.quantize_lut[(uint32_t)(r >> 5) | ((uint32_t)(g >> 5) << 3) | ((uint32_t)(b >> 5) << 6)];
}

static void crt_build_quantize_lut(void)
{
    int r;
    int g;
    int b;

    for (b = 0; b < 8; ++b)
    {
        for (g = 0; g < 8; ++g)
        {
            for (r = 0; r < 8; ++r)
            {
                int i;
                int best;
                uint32_t best_distance;
                int rr;
                int gg;
                int bb;

                rr = r * 255 / 7;
                gg = g * 255 / 7;
                bb = b * 255 / 7;
                best = 0;
                best_distance = 0xFFFFFFFFu;

                for (i = 0; i < 256; ++i)
                {
                    int dr;
                    int dg;
                    int db;
                    uint32_t distance;

                    dr = rr - (int)g_crt.palette[i].r;
                    dg = gg - (int)g_crt.palette[i].g;
                    db = bb - (int)g_crt.palette[i].b;

                    distance = (uint32_t)(dr * dr) + (uint32_t)(dg * dg) + (uint32_t)(db * db);

                    if (distance < best_distance)
                    {
                        best_distance = distance;
                        best = i;
                    }
                }

                g_crt.quantize_lut[r | (g << 3) | (b << 6)] = (uint8_t)best;
            }
        }
    }
}

#if CRT_SHADER_ENABLE
static void crt_build_fast_tables(void)
{
    int i;

    for (i = 0; i < 1276; ++i)
        crt_bloom_lut[i] = i > 153 ? (uint16_t)((i - 153) >> 2) : 0u;

    for (i = 0; i < (int)CRT_WIDTH; ++i)
        crt_noise_x[i] = (uint32_t)i * 374761393u;

    for (i = 0; i < (int)CRT_HEIGHT; ++i)
        crt_noise_y[i] = (uint32_t)i * 668265263u;

    for (i = 0; i < (int)CRT_PERSISTENCE_STORAGE_SIZE; ++i)
        crt_persistence_memory[i] = (uint16_t)(i / 10u);

    for (i = 0; i < (int)CRT_PERSISTENCE_ROW_COUNT; ++i)
        crt_persistence_rows[i] = crt_persistence_memory + (uint32_t)i * CRT_PERSISTENCE_ROW_STRIDE;

    // Beam
    {
        uint32_t beam_i;

        for (beam_i = 0; beam_i < CRT_BEAM_LUT_SIZE; ++beam_i)
        {
            float exponent;
            exponent = (float)beam_i * (CRT_BEAM_LUT_MAX_EXP / (float)CRT_BEAM_LUT_SIZE);
            crt_beam_exp_lut[beam_i] = (uint16_t)(crt_exp(-exponent) * 256.0f + 0.5f);
        }
    }

    // // Beam
    // {
    //     uint32_t i;
    //
    //     for (i = 0; i < CRT_BEAM_LUT_SIZE; ++i)
    //     {
    //         float exponent;
    //
    //         exponent = (float)i *
    //         (CRT_BEAM_LUT_MAX_EXP / (float)CRT_BEAM_LUT_SIZE);
    //
    //         crt_beam_exp_lut[i] =
    //         (uint16_t)(crt_exp(-exponent) * 256.0f + 0.5f);
    //     }
    // }
}

static void crt_build_static_tables(void)
{
    int x;
    int y;

    for (y = 0; y < (int)CRT_HEIGHT; ++y)
    {
        float uv_y;
        float angle;
        float value;

        uv_y = ((float)y + 0.5f) / (float)CRT_HEIGHT;
        angle = uv_y * (float)CRT_HEIGHT * crt_pi;
        value = 0.9f + 0.1f * (float)sin((double)angle);    // 🔦 Scanlines

        crt_scanline_mul[y] = (uint16_t)(crt_clamp01f(value) * 256.0f + 0.5f);
    }

    for (x = 0; x < (int)CRT_WIDTH; ++x)
    {
        float u;
        float mask;

        u = ((float)x + 0.5f) / (float)CRT_WIDTH;
        mask = crt_fractf(u * 320.0f / 3.0f);       // Vertical lines; 🎭 RGB MASK

        crt_mask_r[x] = (uint8_t)(crt_smoothstepf(0.00f, 0.15f, mask) * 255.0f + 0.5f);
        crt_mask_g[x] = (uint8_t)(crt_smoothstepf(0.33f, 0.48f, mask) * 255.0f + 0.5f);
        crt_mask_b[x] = (uint8_t)(crt_smoothstepf(0.66f, 0.81f, mask) * 255.0f + 0.5f);
    }

    for (y = 0; y < (int)CRT_HEIGHT; ++y)
    {
        for (x = 0; x < (int)CRT_WIDTH; ++x)
        {
            float u;
            float v;
            float px;
            float py;
            float dist;
            float vignette;
            float highlight;
            uint32_t source_x;
            uint32_t source_y;
            float r2;
            float factor;
            float du;
            float dv;

            u = ((float)x + 0.5f) / (float)CRT_WIDTH;
            v = ((float)y + 0.5f) / (float)CRT_HEIGHT;

            du = (u - 0.5f) * 0.92f;
            dv = (v - 0.5f) * 0.92f;

            px = du * 2.0f;
            py = dv * 2.0f;

            r2 = px * px + py * py;
            factor = 1.0f + r2 * 0.125f;    // 🪩

            px *= factor;
            py *= factor;

            u = px * 0.5f + 0.5f;
            v = py * 0.5f + 0.5f;

            if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f)
            {
                crt_source_map[y * CRT_WIDTH + x] = 0x80000000u;
                continue;
            }

            source_x = (uint32_t)(u * (float)CRT_WIDTH);
            source_y = (uint32_t)(v * (float)CRT_HEIGHT);

            if (source_x >= CRT_WIDTH)
                source_x = CRT_WIDTH - 1u;

            if (source_y >= CRT_HEIGHT)
                source_y = CRT_HEIGHT - 1u;

            crt_source_map[y * CRT_WIDTH + x] = (source_y * CRT_WIDTH + source_x) | (source_x << 17);

            px = u - 0.5f;
            py = v - 0.5f;

            dist = px * px + py * py;

            vignette = crt_smoothstepf(0.60f, 0.30f, dist); // 🔍
            vignette *= 1.0f - (float)sin((double)u * 6.0) * 0.02f;

            crt_vignette_mul[y * CRT_WIDTH + x] = (uint8_t)(crt_clamp01f(vignette) * 255.0f + 0.5f);

            // glass highlight
            highlight = crt_smoothstepf(0.6f, 0.2f, (px * 2.0f) * (px * 2.0f) + (py * 2.0f) * (py * 2.0f));
            crt_glass_mul[y * CRT_WIDTH + x] = (uint8_t)(crt_clamp01f(highlight) * 255.0f + 0.5f);
        }
    }

    for (x = 0; x < 256; ++x)
    {
        uint32_t ir;
        uint32_t ig;
        uint32_t ib;
        uint16_t gr;
        uint16_t gg;
        uint16_t gb;

        ir = ((uint32_t)x * 95u + 50u) / 100u;
        ig = ((uint32_t)x * 105u + 50u) / 100u;
        ib = ((uint32_t)x * 95u + 50u) / 100u;

        gr = crt_gamma_value((float)ir / 256.0f);
        gg = crt_gamma_value((float)ig / 256.0f);
        gb = crt_gamma_value((float)ib / 256.0f);

        crt_gamma_fast_r[x] = gr;
        crt_gamma_fast_g[x] = gg;
        crt_gamma_fast_b[x] = gb > 0u ? (uint16_t)((gb * 92u + 50u) / 100u) : 0u;
    }
}


static void crt_build_scan_beam(void)
{
    int y;
    float position;
    float phase;
    const float lut_scale =
        (float)CRT_BEAM_LUT_SIZE / CRT_BEAM_LUT_MAX_EXP;

    phase = g_crt.time * 0.25f;
    position = crt_fractf(phase);

    for (y = 0; y < (int)CRT_HEIGHT; ++y)
    {
        float v;
        float distance;
        float exponent;
        uint32_t index;

        v = ((float)y + 0.5f) / (float)CRT_HEIGHT;
        distance = crt_absf(v - position);

        exponent = distance * 40.0f;

        if (exponent >= CRT_BEAM_LUT_MAX_EXP)
        {
            crt_beam[y] = 0;
            continue;
        }

        index = (uint32_t)(exponent * lut_scale);

        crt_beam[y] = crt_beam_exp_lut[index];
    }
}

#endif // CRT_SHADER_ENABLE

static inline uint8_t crt_palette_r(uint8_t index)
{
    return g_crt.palette[index].r;
}

static inline uint8_t crt_palette_g(uint8_t index)
{
    return g_crt.palette[index].g;
}

static inline uint8_t crt_palette_b(uint8_t index)
{
    return g_crt.palette[index].b;
}

static inline uint16_t crt_mul8(uint16_t a, uint16_t b)
{
    return (uint16_t)((a * b + 128u) >> 8);
}

static inline uint16_t crt_mul255(uint16_t a, uint8_t b)
{
    return (uint16_t)(((uint32_t)a * b + 127u) / 255u); // or "return (uint16_t)((a * b + 128u) >> 8);" Not sure...
}

static inline uint8_t crt_add_sat(uint16_t value)
{
    return value > 255u ? 255u : (uint8_t)value;
}

static void crt_release_allocations(void)
{
    pool_free(crt_work_memory);
    crt_work_memory = NULL;

    pool_free(crt_source_map);
    crt_source_map = NULL;

    pool_free(crt_vignette_mul);
    crt_vignette_mul = NULL;

    pool_free(crt_glass_mul);
    crt_glass_mul = NULL;

    pool_free(crt_persistence_memory);
    crt_persistence_memory = NULL;

    {
        int i;

        for (i = 0; i < (int)CRT_PERSISTENCE_ROW_COUNT; ++i)
            crt_persistence_rows[i] = NULL;
    }
}

void crt_shutdown(void)
{
    crt_release_allocations();
    memset(&g_crt, 0, sizeof(g_crt));
}

bool crt_init(void)
{
    if (g_crt.initialized)
        return true;

    crt_work_memory = NULL;
    crt_source_map = NULL;
    crt_vignette_mul = NULL;
    crt_glass_mul = NULL;
    crt_persistence_memory = NULL;

    crt_work_memory = pool_alloc(CRT_PIXELS);
    if (crt_work_memory == NULL)
        goto fail;

#if CRT_SHADER_ENABLE
    crt_persistence_memory =
    pool_alloc(CRT_PERSISTENCE_STORAGE_SIZE * sizeof(uint16_t));
    if (crt_persistence_memory == NULL)
        goto fail;

    crt_source_map =
        pool_alloc(CRT_PIXELS * sizeof(uint32_t));
    if (crt_source_map == NULL)
        goto fail;

    crt_vignette_mul = pool_alloc(CRT_PIXELS);
    if (crt_vignette_mul == NULL)
        goto fail;

    crt_glass_mul = pool_alloc(CRT_PIXELS);
    if (crt_glass_mul == NULL)
        goto fail;
#endif

    memset(&g_crt, 0, sizeof(g_crt));

    surface_init(
        &g_crt.work,
        crt_work_memory,
        CRT_WIDTH,
        CRT_HEIGHT
    );

    g_crt.crt_enabled = false;
    g_crt.collapse_active = false;
    g_crt.collapse_progress = 0.0f;
    g_crt.frame = 0;
    g_crt.time = 0.0f;

#if CRT_SHADER_ENABLE
    crt_build_fast_tables();
    crt_build_static_tables();
#endif

    g_crt.initialized = true;

    return true;

fail:
    crt_release_allocations();
    return false;
}

void crt_set_palette(const uint8_t *palette_rgb)
{
    int i;
    bool changed;

    if (!g_crt.initialized || palette_rgb == NULL)  return;

    changed = false;

    for (i = 0; i < 256; ++i)
    {
        uint8_t r;
        uint8_t g;
        uint8_t b;

        r = palette_rgb[i * 3 + 0];
        g = palette_rgb[i * 3 + 1];
        b = palette_rgb[i * 3 + 2];

        if (g_crt.palette[i].r != r ||
            g_crt.palette[i].g != g ||
            g_crt.palette[i].b != b)
            changed = true;

        g_crt.palette[i].r = r;
        g_crt.palette[i].g = g;
        g_crt.palette[i].b = b;
        crt_palette_rgb[i] = (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16);
    }

    if (!g_crt.palette_valid || changed)
    {
        g_crt.palette_valid = true;
        crt_build_quantize_lut();
    }
}

void crt_reset(void)
{
    if (!g_crt.initialized) return;

    g_crt.frame = 0;
    g_crt.time = 0.0f;
    g_crt.collapse_progress = 0.0f;
    g_crt.collapse_active = false;

    #if CRT_SHADER_ENABLE
    if (g_crt.crt_enabled)
        crt_build_scan_beam();
    #endif
}

void crt_update_time(float time)
{
    if (!g_crt.initialized) return;

    g_crt.time = time;

    #if CRT_SHADER_ENABLE
    if (!g_crt.crt_enabled) return;

    crt_build_scan_beam();
    #endif
}

void crt_start_collapse(void)
{
    if (!g_crt.initialized) return;

    g_crt.collapse_active = true;
    g_crt.collapse_progress = 0.0f;
}

bool crt_update_collapse(float dt)
{
    if (!g_crt.collapse_active) return false;

    if (dt < 0.0f)
        dt = 0.0f;

    g_crt.collapse_progress += dt * 2.0f;

    if (g_crt.collapse_progress >= 1.0f)
    {
        g_crt.collapse_progress = 1.0f;
        g_crt.collapse_active = false;
        return true;
    }

    return false;
}

bool crt_is_collapsing(void)
{
    return g_crt.collapse_active;
}

// NOTE: Pixel madness: Every destination pixel is processed every frame. Good for Winter. Keeps the room warm.
void crt_apply(const Surface *source, Surface *destination)
{
    int x;
    int y;
    uint16_t glass_time;
    const uint32_t *palette_rgb;
    const uint8_t *src;
    uint8_t *dst;

    if (!g_crt.initialized ||
        source == NULL ||
        destination == NULL ||
        source == destination ||
        source->pixels == NULL ||
        destination->pixels == NULL)
        return;

    if (source->width != CRT_WIDTH ||
        source->height != CRT_HEIGHT ||
        destination->width != CRT_WIDTH ||
        destination->height != CRT_HEIGHT)
        return;

#if !CRT_SHADER_ENABLE
    simd_memcpy(destination->pixels, source->pixels, CRT_PIXELS);
    return;
#endif

    if (!g_crt.crt_enabled || !g_crt.palette_valid)
    {
        simd_memcpy(destination->pixels, source->pixels, CRT_PIXELS);
        return;
    }

    glass_time = (uint16_t)((0.3f + 0.2f * (float)sin((double)g_crt.time * 0.5)) * 256.0f + 0.5f);

    palette_rgb = crt_palette_rgb;
    src = source->pixels;
    dst = destination->pixels;

    {
        const uint32_t frame_seed = g_crt.frame * 2246822519u;

        for (y = 0; y < (int)CRT_HEIGHT; ++y)
        {
            uint16_t scanline;
            uint16_t beam;
            uint16_t beam_add;
            uint32_t row_base;
            const uint32_t *map_ptr;
            const uint8_t *vignette_ptr;
            const uint8_t *glass_ptr;
            const uint8_t *mask_r_ptr;
            const uint8_t *mask_g_ptr;
            const uint8_t *mask_b_ptr;
            const uint32_t *noise_x_ptr;
            uint8_t *dst_ptr;
            uint32_t noise_row_seed;

            scanline = crt_scanline_mul[y];
            beam = crt_beam[y];
            beam_add = (uint16_t)((beam * 20u) >> 8);

            row_base = (uint32_t)y * CRT_WIDTH;

            map_ptr = crt_source_map + row_base;
            vignette_ptr = crt_vignette_mul + row_base;
            glass_ptr = crt_glass_mul + row_base;

            mask_r_ptr = crt_mask_r;
            mask_g_ptr = crt_mask_g;
            mask_b_ptr = crt_mask_b;
            noise_x_ptr = crt_noise_x;

            dst_ptr = dst + row_base;
            noise_row_seed = crt_noise_y[y] + frame_seed;

            for (x = 0; x < (int)CRT_WIDTH; ++x)
            {
                uint32_t map_code;
                uint32_t mapped;
                uint32_t mapped_x;
                uint32_t mapped_y;
                uint16_t r;
                uint16_t g;
                uint16_t b;
                uint16_t sr;
                uint16_t sg;
                uint16_t sb;
                uint16_t bloom_r;
                uint16_t bloom_g;
                uint16_t bloom_b;
                uint8_t vignette;
                uint8_t highlight;
                uint16_t noise;
                uint16_t reflection;
                uint16_t fade_r;
                uint16_t fade_g;
                uint16_t fade_b;
                uint32_t rgb;
                uint32_t rgb_red;
                uint32_t rgb_green;
                uint32_t rgb_blue;
                uint32_t neighbor_rgb;
                uint32_t up_rgb;

#if CRT_CHROMATIC_ABERRATION
                uint32_t red_index;
                uint32_t blue_index;
                uint32_t mapped_row;
#endif

                map_code = *map_ptr++;

                if (map_code & 0x80000000u)
                {
                    ++mask_r_ptr;
                    ++mask_g_ptr;
                    ++mask_b_ptr;
                    ++vignette_ptr;
                    ++glass_ptr;
                    ++noise_x_ptr;

                    *dst_ptr++ = 0;
                    continue;
                }

                mapped = map_code & 0x1FFFFu;
                mapped_x = map_code >> 17;
                mapped_y = mapped / CRT_WIDTH;

#if CRT_CHROMATIC_ABERRATION
                mapped_row = mapped - mapped_x;

                red_index = mapped_row + (mapped_x + 1u < CRT_WIDTH ? mapped_x + 1u : mapped_x);
                blue_index = mapped_row + (mapped_x > 0u ? mapped_x - 1u : mapped_x);

                rgb_red = palette_rgb[src[red_index]];
                rgb_green = palette_rgb[src[mapped]];
                rgb_blue = palette_rgb[src[blue_index]];
#else
                rgb_green = palette_rgb[src[mapped]];
                rgb_red = rgb_green;
                rgb_blue = rgb_green;
#endif

                r = (uint16_t)(rgb_red & 0xFFu);
                g = (uint16_t)((rgb_green >> 8) & 0xFFu);
                b = (uint16_t)((rgb_blue >> 16) & 0xFFu);

                r = crt_mul8(r, scanline);
                g = crt_mul8(g, scanline);
                b = crt_mul8(b, scanline);

                r = crt_mul8(r, *mask_r_ptr++);
                g = crt_mul8(g, *mask_g_ptr++);
                b = crt_mul8(b, *mask_b_ptr++);

                sr = (uint16_t)(rgb_green & 0xFFu);
                sg = (uint16_t)((rgb_green >> 8) & 0xFFu);
                sb = (uint16_t)((rgb_green >> 16) & 0xFFu);

                if (mapped_x > 0u)
                {
                    neighbor_rgb = palette_rgb[src[mapped - 1u]];
                    sr += (uint16_t)(neighbor_rgb & 0xFFu);
                    sg += (uint16_t)((neighbor_rgb >> 8) & 0xFFu);
                    sb += (uint16_t)((neighbor_rgb >> 16) & 0xFFu);
                }

                if (mapped_x + 1u < CRT_WIDTH)
                {
                    neighbor_rgb = palette_rgb[src[mapped + 1u]];
                    sr += (uint16_t)(neighbor_rgb & 0xFFu);
                    sg += (uint16_t)((neighbor_rgb >> 8) & 0xFFu);
                    sb += (uint16_t)((neighbor_rgb >> 16) & 0xFFu);
                }

                if (mapped_y > 0u)
                {
                    up_rgb = palette_rgb[src[mapped - CRT_WIDTH]];
                    sr += (uint16_t)(up_rgb & 0xFFu);
                    sg += (uint16_t)((up_rgb >> 8) & 0xFFu);
                    sb += (uint16_t)((up_rgb >> 16) & 0xFFu);
                }
                else
                {
                    up_rgb = rgb_green;
                }

                if (mapped_y + 1u < CRT_HEIGHT)
                {
                    neighbor_rgb = palette_rgb[src[mapped + CRT_WIDTH]];
                    sr += (uint16_t)(neighbor_rgb & 0xFFu);
                    sg += (uint16_t)((neighbor_rgb >> 8) & 0xFFu);
                    sb += (uint16_t)((neighbor_rgb >> 16) & 0xFFu);
                }

                bloom_r = crt_bloom_lut[sr];
                bloom_g = crt_bloom_lut[sg];
                bloom_b = crt_bloom_lut[sb];

                r = crt_add_sat(r + bloom_r);
                g = crt_add_sat(g + bloom_g);
                b = crt_add_sat(b + bloom_b);

                r = crt_gamma_fast_r[r];
                g = crt_gamma_fast_g[g];
                b = crt_gamma_fast_b[b];

                rgb = up_rgb;

                r = crt_persistence_rows[r][rgb & 0xFFu];
                g = crt_persistence_rows[g][(rgb >> 8) & 0xFFu];
                b = crt_persistence_rows[b][(rgb >> 16) & 0xFFu];

                vignette = *vignette_ptr++;

                if (vignette != 255u)
                {
                    r = crt_mul255(r, vignette);
                    g = crt_mul255(g, vignette);
                    b = crt_mul255(b, vignette);
                }

                r += beam_add;
                g += beam_add;
                b += beam_add;

                highlight = *glass_ptr++;
                reflection = crt_mul255(highlight, glass_time);

                r += (uint16_t)((reflection * 45u) >> 8);
                g += (uint16_t)((reflection * 51u) >> 8);
                b += (uint16_t)((reflection * 64u) >> 8);

                {
                    uint32_t noise_hash;

                    noise_hash = *noise_x_ptr++ + noise_row_seed;
                    noise_hash ^= noise_hash >> 13;
                    noise_hash *= 1274126177u;
                    noise_hash ^= noise_hash >> 16;

                    noise = (uint16_t)(noise_hash >> 29);
                }

                r += noise;
                g += noise;
                b += noise;

                fade_r = r > 255u ? 255u : r;
                fade_g = g > 255u ? 255u : g;
                fade_b = b > 255u ? 255u : b;

                *dst_ptr++ = crt_quantize_fast(fade_r, fade_g, fade_b);
            }
        }
    }

    ++g_crt.frame;
}

static inline uint8_t crt_collapse_quantize(
    uint8_t index,
    uint32_t boost,
    uint16_t fade)
{
    uint32_t r;
    uint32_t g;
    uint32_t b;

    r = (uint16_t)((crt_palette_r(index) * boost) >> 8);
    g = (uint16_t)((crt_palette_g(index) * boost) >> 8);
    b = (uint16_t)((crt_palette_b(index) * boost) >> 8);

    r = (uint16_t)((r * fade) >> 8);
    g = (uint16_t)((g * fade) >> 8);
    b = (uint16_t)((b * fade) >> 8);

    return crt_quantize(r, g, b);
}

void crt_apply_collapse(
    const Surface *source,
    Surface *destination,
    float progress)
{
    int x;
    int y;
    float t;
    float v_shrink;
    float h_shrink;
    uint32_t boost;
    uint16_t fade;

    if (!g_crt.initialized ||
        source == NULL ||
        destination == NULL ||
        source == destination ||
        source->pixels == NULL ||
        destination->pixels == NULL)
        return;

    if (source->width != CRT_WIDTH ||
        source->height != CRT_HEIGHT ||
        destination->width != CRT_WIDTH ||
        destination->height != CRT_HEIGHT)
        return;

    if (!g_crt.palette_valid)
    {
        simd_memcpy(destination->pixels, source->pixels, CRT_PIXELS);
        return;
    }

    t = crt_clamp01f(progress);

    if (t < 0.5f)
        v_shrink = 1.0f - (t * 2.0f) * 0.98f;
    else
        v_shrink = 0.02f;

    h_shrink = 1.0f;

    if (t > 0.5f)
        h_shrink = crt_maxf(1.0f - (t - 0.5f) * 2.0f * 0.98f, 0.0f);

    boost = (uint16_t)(256.0f /
    crt_maxf(v_shrink * h_shrink, 0.05f));

    if (boost > 5120u)
        boost = 5120u;

    fade = (uint16_t)((1.0f - t * 0.3f) * 256.0f + 0.5f);

    for (y = 0; y < (int)CRT_HEIGHT; ++y)
    {
        float uv_y;
        float half_v;

        uv_y = ((float)y + 0.5f) / (float)CRT_HEIGHT;
        half_v = v_shrink * 0.5f;

        for (x = 0; x < (int)CRT_WIDTH; ++x)
        {
            float uv_x;
            float half_h;
            float sample_u;
            float sample_v;
            uint32_t source_x;
            uint32_t source_y;
            uint8_t index;

            uv_x = ((float)x + 0.5f) / (float)CRT_WIDTH;
            half_h = h_shrink * 0.5f;

            if (crt_absf(uv_y - 0.5f) > half_v || crt_absf(uv_x - 0.5f) > half_h)
            {
                destination->pixels[(uint32_t)y * CRT_WIDTH + (uint32_t)x] = crt_quantize(0, 0, 0);
                continue;
            }

            sample_u = 0.5f + (uv_x - 0.5f) / crt_maxf(h_shrink, 0.001f);
            sample_v = 0.5f + (uv_y - 0.5f) / crt_maxf(v_shrink, 0.001f);

            if (sample_u < 0.0f || sample_u > 1.0f || sample_v < 0.0f || sample_v > 1.0f)
            {
                destination->pixels[(uint32_t)y * CRT_WIDTH + (uint32_t)x] = crt_quantize(0, 0, 0);
                continue;
            }

            source_x = (uint32_t)(sample_u * (float)CRT_WIDTH);
            source_y = (uint32_t)(sample_v * (float)CRT_HEIGHT);

            if (source_x >= CRT_WIDTH)
                source_x = CRT_WIDTH - 1u;
            if (source_y >= CRT_HEIGHT)
                source_y = CRT_HEIGHT - 1u;

            index = source->pixels[source_y * CRT_WIDTH + source_x];

            destination->pixels[(uint32_t)y * CRT_WIDTH + (uint32_t)x] = crt_collapse_quantize(index, boost, fade);
        }
    }
}

// Getter
void crt_enable(bool enabled)
{
    if (!g_crt.initialized) return;

    #if CRT_SHADER_ENABLE
    g_crt.crt_enabled = enabled;

    if (enabled)
        crt_build_scan_beam();
    #else
    (void)enabled;
    g_crt.crt_enabled = false;
    #endif
}

bool crt_is_enabled(void)
{
    if (!g_crt.initialized) return false;

    return g_crt.crt_enabled;
}
