
// GLASS_shader.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "GLASS_shader.h"

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include "framebuffer.h" // IWYU pragma: keep
#include "libc_compat.h"
#include "pool.h"
#include "SIMD.h"
#include "vga_palette.h"

#include <immintrin.h>

#define GLASS_PI        3.14159265358979323846f
#define GLASS_TWO_PI    6.28318530717958647692f
#define GLASS_GRAVITY   900
#define GLASS_MAX_DT    0.05f
#define GLASS_FP(v)     ((int32_t)((v) * GLASS_FP_ONE))

#define GLASS_EDGE_SHIFT 16
#define GLASS_EDGE_ONE   65536

typedef struct
{
    int32_t x;
    int32_t dx;

    int32_t y_start;
    int32_t y_end;

    bool active;
} GlassRasterEdge;

typedef struct
{
    float x;
    float y;
} GlassPoint;


GLASSShader g_glass;


static uint32_t glass_random(void)
{
    uint32_t x = g_glass.random_seed;

    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;

    g_glass.random_seed = x;

    return x;
}

static int32_t glass_random_range(int32_t minimum, int32_t maximum)
{
    uint32_t range = (uint32_t)(maximum - minimum + 1);

    return minimum + (int32_t)(glass_random() % range);
}

static float glass_random_float(float minimum, float maximum)
{
    return minimum + ((float)(glass_random() & 0xFFFFu) / 65535.0f) * (maximum - minimum);
}

static int32_t glass_mul_fixed(int32_t a, int32_t b)
{
    return (int32_t)(((int64_t)a * b) >> GLASS_FP_SHIFT);
}

static int32_t glass_to_fixed(float value)
{
    return (int32_t)(value * (float)GLASS_FP_ONE);
}

static float glass_to_float(int32_t value)
{
    return (float)value / (float)GLASS_FP_ONE;
}

static uint8_t glass_find_palette_color(
    const uint8_t *palette,
    uint8_t r,
    uint8_t g,
    uint8_t b)
{
    uint32_t i;
    uint32_t best_distance = UINT32_MAX;
    uint8_t best_index = 0;

    for (i = 0; i < 256u; ++i)
    {
        int32_t dr = (int32_t)palette[i * 3u] - r;
        int32_t dg = (int32_t)palette[i * 3u + 1u] - g;
        int32_t db = (int32_t)palette[i * 3u + 2u] - b;

        uint32_t distance = (uint32_t)(dr * dr + dg * dg + db * db);

        if (distance < best_distance)
        {
            best_distance = distance;
            best_index = (uint8_t)i;
        }
    }

    return best_index;
}

bool glass_init(void)
{
    if (g_glass.initialized)
        return true;

    g_glass.snapshot_memory = NULL;
    g_glass.output_memory = NULL;

    g_glass.backend = simd_level();

    libc_compat_trig_init();

    // AVX2 32-bit gathers may read up to 3 bytes past the final pixel.
    g_glass.snapshot_memory = pool_alloc(GLASS_PIXELS + 3u);

    if (!g_glass.snapshot_memory)
        return false;

    g_glass.output_memory = pool_alloc(GLASS_PIXELS);

    if (!g_glass.output_memory)
    {
        pool_free(g_glass.snapshot_memory);
        g_glass.snapshot_memory = NULL;

        return false;
    }

    surface_init(
        &g_glass.snapshot,
        g_glass.snapshot_memory,
        GLASS_WIDTH,
        GLASS_HEIGHT);

    surface_init(
        &g_glass.output,
        g_glass.output_memory,
        GLASS_WIDTH,
        GLASS_HEIGHT);

    g_glass.random_seed = 0xA341316Cu;
    g_glass.active = false;
    g_glass.elapsed = 0.0f;
    g_glass.frame = 0;

    g_glass.enabled = true;
    g_glass.active = false;

    g_glass.initialized = true;

    return true;
}

void glass_shutdown(void)
{
    if (g_glass.snapshot_memory != NULL)
        pool_free(g_glass.snapshot_memory);

    if (g_glass.output_memory != NULL)
        pool_free(g_glass.output_memory);

    g_glass.snapshot_memory = NULL;
    g_glass.output_memory = NULL;

    g_glass.snapshot.pixels = NULL;
    g_glass.output.pixels = NULL;

    g_glass.initialized = false;
    g_glass.active = false;
}

static uint32_t glass_clip_polygon(
    const GlassPoint *input,
    uint32_t input_count,
    GlassPoint *output,
    float a,
    float b,
    float c)
{
    uint32_t output_count = 0;
    uint32_t i;

    for (i = 0; i < input_count; ++i)
    {
        const GlassPoint *p0 = &input[i];
        const GlassPoint *p1 = &input[(i + 1u) % input_count];

        float d0 = c - (a * p0->x + b * p0->y);
        float d1 = c - (a * p1->x + b * p1->y);

        bool inside0 = d0 >= 0.0f;
        bool inside1 = d1 >= 0.0f;

        if (inside0 != inside1)
        {
            float t = d0 / (d0 - d1);

            if (output_count < 40u)
            {
                output[output_count].x = p0->x + (p1->x - p0->x) * t;
                output[output_count].y = p0->y + (p1->y - p0->y) * t;
                ++output_count;
            }
        }

        if (inside1 && output_count < 40u)
        {
            output[output_count++] = *p1;
        }
    }

    return output_count;
}

static void glass_build_geometry(void)
{
    float seed_x[GLASS_SHARD_COUNT];
    float seed_y[GLASS_SHARD_COUNT];

    bool seed_enabled[GLASS_SHARD_COUNT];

    uint32_t seed_count = 0;
    uint32_t i;
    uint32_t j;

    for (i = 0; i < GLASS_SHARD_COUNT; ++i)
    {
        g_glass.shards[i].active = false;
        g_glass.shards[i].vertex_count = 0;
    }

    float impact_x = glass_to_float(g_glass.impact_x);
    float impact_y = glass_to_float(g_glass.impact_y);

    const uint32_t columns = 6u;
    const uint32_t rows = 4u;

    float cell_width = (float)GLASS_WIDTH / (float)columns;
    float cell_height = (float)GLASS_HEIGHT / (float)rows;

    for (i = 0; i < GLASS_SHARD_COUNT; ++i)
        seed_enabled[i] = true;


    {   // NOTE: tune
        uint32_t remove_count = glass_random_range(8, 9);

        for (i = 0; i < remove_count; ++i)
        {
            uint32_t index;

            do
            {
                index = (uint32_t)glass_random_range(0, (int32_t)GLASS_SHARD_COUNT - 1);
            }
            while (!seed_enabled[index]);

            seed_enabled[index] = false;
        }
    }

    // Generate the remaining Voronoi seeds.
    for (i = 0; i < GLASS_SHARD_COUNT; ++i)
    {
        uint32_t column = i % columns;
        uint32_t row = i / columns;

        float x;
        float y;

        if (!seed_enabled[i])
            continue;

        x = ((float)column + 0.5f) * cell_width;
        y = ((float)row + 0.5f) * cell_height;

        x += glass_random_float(-0.38f, 0.38f) * cell_width;
        y += glass_random_float(-0.38f, 0.38f) * cell_height;

        seed_x[seed_count] = maxf(
            1.0f,
            minf((float)GLASS_WIDTH - 1.0f, x));

        seed_y[seed_count] = maxf(
            1.0f,
            minf((float)GLASS_HEIGHT - 1.0f, y));

        ++seed_count;
    }

    for (i = seed_count; i < GLASS_SHARD_COUNT; ++i)
        g_glass.shards[i].active = false;

    for (i = 0; i < seed_count; ++i)
    {
        GlassPoint polygon_a[40];
        GlassPoint polygon_b[40];

        GlassPoint *input = polygon_a;
        GlassPoint *output = polygon_b;

        uint32_t vertex_count = 4u;

        float cx = 0.0f;
        float cy = 0.0f;

        float dx;
        float dy;
        float distance;
        float speed;

        GlassShard *shard = &g_glass.shards[i];

        input[0].x = 0.0f;
        input[0].y = 0.0f;

        input[1].x = (float)GLASS_WIDTH;
        input[1].y = 0.0f;

        input[2].x = (float)GLASS_WIDTH;
        input[2].y = (float)GLASS_HEIGHT;

        input[3].x = 0.0f;
        input[3].y = (float)GLASS_HEIGHT;

        for (j = 0; j < seed_count && vertex_count >= 3u; ++j)
        {
            float a;
            float b;
            float c;

            GlassPoint *temp;

            if (i == j)
                continue;

            a = 2.0f * (seed_x[j] - seed_x[i]);
            b = 2.0f * (seed_y[j] - seed_y[i]);

            c = seed_x[j] * seed_x[j] +
                seed_y[j] * seed_y[j] -
                seed_x[i] * seed_x[i] -
                seed_y[i] * seed_y[i];

            vertex_count = glass_clip_polygon(
                input,
                vertex_count,
                output,
                a,
                b,
                c);

            temp = input;
            input = output;
            output = temp;
        }

        if (vertex_count < 3u || vertex_count > GLASS_MAX_VERTICES)
        {
            shard->active = false;
            continue;
        }

        for (j = 0; j < vertex_count; ++j)
        {
            shard->original[j].x = glass_to_fixed(input[j].x);
            shard->original[j].y = glass_to_fixed(input[j].y);

            cx += input[j].x;
            cy += input[j].y;
        }

        cx /= (float)vertex_count;
        cy /= (float)vertex_count;

        shard->vertex_count = vertex_count;

        shard->cx = cx;
        shard->cy = cy;

        shard->radius = 0.0f;

        for (j = 0; j < vertex_count; ++j)
        {
            float ox = input[j].x - cx;
            float oy = input[j].y - cy;

            float r2 = ox * ox + oy * oy;

            if (r2 > shard->radius)
                shard->radius = r2;
        }

        shard->radius = Q_sqrt(shard->radius);

        shard->position.x = 0;
        shard->position.y = 0;

        dx = cx - impact_x;
        dy = cy - impact_y;

        distance = Q_sqrt(dx * dx + dy * dy);

        if (distance > 0.001f)
        {
            speed = glass_random_float(35.0f, 110.0f);

            dx /= distance;
            dy /= distance;
        }
        else
        {
            dx = glass_random_float(-1.0f, 1.0f);
            dy = glass_random_float(-1.0f, 1.0f);

            distance = Q_sqrt(dx * dx + dy * dy);

            if (distance > 0.001f)
            {
                dx /= distance;
                dy /= distance;
            }

            speed = glass_random_float(35.0f, 110.0f);
        }

        shard->velocity.x = glass_to_fixed(dx * speed + glass_random_float(-15.0f, 15.0f));
        shard->velocity.y = glass_to_fixed(dy * speed + glass_random_float(10.0f, 35.0f));

        shard->angle = 0.0f;

        shard->cos_angle = 1.0f;
        shard->sin_angle = 0.0f;

        shard->angular_velocity = glass_random_float(-3.5f, 3.5f);

        shard->active = true;
    }
}

static void glass_copy_surface(uint8_t *dst, const Surface *src)
{
    uint32_t y;

    for (y = 0; y < GLASS_HEIGHT; ++y)
    {
        simd_memcpy(
            dst + y * GLASS_WIDTH,
            src->pixels + y * src->pitch,
            GLASS_WIDTH);
    }
}

bool glass_start(const Surface *source)
{
    uint8_t palette[256 * 3];

    if (!g_glass.initialized || !g_glass.enabled)
        return false;

    if (source == NULL || source->pixels == NULL)
        return false;

    if (source->width != GLASS_WIDTH || source->height != GLASS_HEIGHT || source->pitch < GLASS_WIDTH)
        return false;

    glass_copy_surface(g_glass.snapshot_memory, source);

    vga_palette_copy_rgb(palette);

    g_glass.shadow_color = glass_find_palette_color(palette, 12, 12, 18);

    g_glass.edge_color = glass_find_palette_color(palette, 150, 165, 185);

    g_glass.highlight_color = glass_find_palette_color(palette, 255, 255, 255);

    g_glass.random_seed ^= 0x9E3779B9u + g_glass.frame;

    if (g_glass.random_seed == 0)
        g_glass.random_seed = 0xA341316Cu;

    g_glass.impact_x = GLASS_FP((float)(GLASS_WIDTH / 2.0f) + (float)glass_random_range(-12, 12));
    g_glass.impact_y = GLASS_FP((float)(GLASS_HEIGHT / 2.0f) + (float)glass_random_range(-10, 10));

    glass_build_geometry();

    g_glass.elapsed = 0.0f;
    g_glass.active = true;

    ++g_glass.frame;

    return true;
}

void glass_update(float dt)
{
    uint32_t i;
    bool any_active = false;
    bool all_below = true;

    if (!g_glass.initialized || !g_glass.active)
        return;

    if (!(dt > 0.0f))
        return;

    if (dt > GLASS_MAX_DT)
        dt = GLASS_MAX_DT;

    {
        int32_t dt_fixed = glass_to_fixed(dt);

        int32_t gravity_step = glass_to_fixed((float)GLASS_GRAVITY * dt);

        for (i = 0; i < GLASS_SHARD_COUNT; ++i)
        {
            GlassShard *shard = &g_glass.shards[i];

            float bottom;

            if (!shard->active)
                continue;

            any_active = true;

            shard->velocity.y += gravity_step;

            shard->position.x += glass_mul_fixed(shard->velocity.x, dt_fixed);
            shard->position.y += glass_mul_fixed(shard->velocity.y, dt_fixed);

            shard->angle += shard->angular_velocity * dt;

            while (shard->angle > GLASS_PI)
                shard->angle -= GLASS_TWO_PI;

            while (shard->angle < -GLASS_PI)
                shard->angle += GLASS_TWO_PI;

            shard->cos_angle = cosf(shard->angle);
            shard->sin_angle = sinf(shard->angle);

            bottom = shard->cy + glass_to_float(shard->position.y) - shard->radius;

            if (bottom < (float)GLASS_HEIGHT)
                all_below = false;
        }
    }

    g_glass.elapsed += dt;

    if (!any_active || all_below || g_glass.elapsed >= GLASS_DURATION)
    {
        g_glass.active = false;
    }
}

static void glass_transform_shard(
    const GlassShard *shard,
    float vx[GLASS_MAX_VERTICES],
    float vy[GLASS_MAX_VERTICES])
{
    uint32_t i;

    float c = shard->cos_angle;
    float s = shard->sin_angle;

    float offset_x = glass_to_float(shard->position.x);
    float offset_y = glass_to_float(shard->position.y);

    for (i = 0; i < shard->vertex_count; ++i)
    {
        float ox = glass_to_float(shard->original[i].x) - shard->cx;
        float oy = glass_to_float(shard->original[i].y) - shard->cy;

        vx[i] = shard->cx + ox * c - oy * s + offset_x;
        vy[i] = shard->cy + ox * s + oy * c + offset_y;
    }
}

static void glass_draw_line(
    uint8_t *dst,
    int x0,
    int y0,
    int x1,
    int y1,
    uint8_t color)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int dy = y1 > y0 ? y1 - y0 : y0 - y1;

    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;

    int error = dx - dy;

    for (;;)
    {
        if ((unsigned)x0 < GLASS_WIDTH && (unsigned)y0 < GLASS_HEIGHT)
        {
            dst[(uint32_t)y0 * GLASS_WIDTH + (uint32_t)x0] = color;
        }

        if (x0 == x1 && y0 == y1)
            break;

        {
            int e2 = error * 2;

            if (e2 > -dy)
            {
                error -= dy;
                x0 += sx;
            }

            if (e2 < dx)
            {
                error += dx;
                y0 += sy;
            }
        }
    }
}

//BEGIN rasterization machinery
#if defined(__GNUC__) || defined(__clang__)

__attribute__((target("avx2")))
static void glass_avx2_sample_span(
    uint8_t *dst,
    const uint8_t *snapshot,
    int count,
    float source_x,
    float source_y,
    float c,
    float s)
{
    const __m256 lanes = _mm256_setr_ps(
        0.0f, 1.0f, 2.0f, 3.0f,
        4.0f, 5.0f, 6.0f, 7.0f);

    const __m256 zero = _mm256_setzero_ps();
    const __m256 max_x = _mm256_set1_ps((float)GLASS_WIDTH);
    const __m256 max_y = _mm256_set1_ps((float)GLASS_HEIGHT);

    const __m256 vc = _mm256_set1_ps(c);
    const __m256 vs = _mm256_set1_ps(s);

    const __m256i zero_i = _mm256_setzero_si256();
    const __m256i width_i = _mm256_set1_epi32(GLASS_WIDTH);
    const __m256i mask_i = _mm256_set1_epi32(255);

    int32_t samples[8];
    int offset = 0;

    while (count >= 8)
    {
        __m256 fx = _mm256_add_ps(
            _mm256_set1_ps(source_x),
            _mm256_mul_ps(lanes, vc));

        __m256 fy = _mm256_sub_ps(
            _mm256_set1_ps(source_y),
            _mm256_mul_ps(lanes, vs));

        __m256 valid_x = _mm256_and_ps(
            _mm256_cmp_ps(fx, zero, _CMP_GE_OQ),
            _mm256_cmp_ps(fx, max_x, _CMP_LT_OQ));

        __m256 valid_y = _mm256_and_ps(
            _mm256_cmp_ps(fy, zero, _CMP_GE_OQ),
            _mm256_cmp_ps(fy, max_y, _CMP_LT_OQ));

        __m256 valid = _mm256_and_ps(valid_x, valid_y);

        __m256i ix = _mm256_cvttps_epi32(fx);
        __m256i iy = _mm256_cvttps_epi32(fy);

        __m256i indices = _mm256_add_epi32(
            _mm256_mullo_epi32(iy, width_i),
            ix);

        __m256i gathered = _mm256_mask_i32gather_epi32(
            zero_i,
            (const int *)snapshot,
            indices,
            _mm256_castps_si256(valid),
            1);

        gathered = _mm256_and_si256(gathered, mask_i);

        _mm256_storeu_si256((__m256i *)samples, gathered);

        {
            int mask = _mm256_movemask_ps(valid);
            int j;

            for (j = 0; j < 8; ++j)
            {
                if (mask & (1 << j))
                    dst[offset + j] = (uint8_t)samples[j];
            }
        }

        source_x += c * 8.0f;
        source_y -= s * 8.0f;

        offset += 8;
        count -= 8;
    }

    while (count > 0)
    {
        if (source_x >= 0.0f && source_x < (float)GLASS_WIDTH && source_y >= 0.0f && source_y < (float)GLASS_HEIGHT)
        {
            int ix = (int)source_x;
            int iy = (int)source_y;

            dst[offset] = snapshot[(uint32_t)iy * GLASS_WIDTH + (uint32_t)ix];
        }

        source_x += c;
        source_y -= s;

        ++offset;
        --count;
    }
}

#endif

static int32_t glass_edge_ceil(int32_t value)
{
    if (value >= 0)
        return (value + GLASS_EDGE_ONE - 1) >> GLASS_EDGE_SHIFT;

    return -((-value) >> GLASS_EDGE_SHIFT);
}

static void glass_edge_init(
    GlassRasterEdge *edge,
    float x0,
    float y0,
    float x1,
    float y1,
    int start_y)
{
    float dy;
    float dx;
    float slope;
    float scan_y;

    edge->active = false;

    if (y0 == y1)
        return;

    if (y0 > y1)
    {
        float temp;

        temp = x0;
        x0 = x1;
        x1 = temp;

        temp = y0;
        y0 = y1;
        y1 = temp;
    }

    dy = y1 - y0;
    dx = x1 - x0;

    slope = dx / dy;

    scan_y = (float)start_y + 0.5f;

    edge->x = (int32_t)((x0 + (scan_y - y0) * slope) * (float)GLASS_EDGE_ONE);
    edge->dx = (int32_t)(slope * (float)GLASS_EDGE_ONE);
    edge->y_start = ceilf_int(y0 - 0.5f);
    edge->y_end = ceilf_int(y1 - 0.5f);

    edge->active = true;
}

static void glass_raster_triangle(
    uint8_t *dst,
    const float vx[3],
    const float vy[3],
    const GlassShard *shard,
    bool textured,
    uint8_t color)
{
    GlassRasterEdge edges[3];

    int start_y;
    int end_y;
    int y;
    int i;

    float min_y;
    float max_y;

    float c = 1.0f;
    float s = 0.0f;

    float source_cx = 0.0f;
    float source_cy = 0.0f;

    float offset_x = 0.0f;
    float offset_y = 0.0f;

    min_y = minf(vy[0], minf(vy[1], vy[2]));
    max_y = maxf(vy[0], maxf(vy[1], vy[2]));

    start_y = ceilf_int(min_y - 0.5f);
    end_y   = ceilf_int(max_y - 0.5f);

    if (end_y <= 0 || start_y >= GLASS_HEIGHT)
        return;

    if (start_y < 0)
        start_y = 0;

    if (end_y > GLASS_HEIGHT)
        end_y = GLASS_HEIGHT;

    if (start_y >= end_y)
        return;

    if (textured)
    {
        c = shard->cos_angle;
        s = shard->sin_angle;

        source_cx = shard->cx;
        source_cy = shard->cy;

        offset_x = glass_to_float(shard->position.x);
        offset_y = glass_to_float(shard->position.y);
    }

    for (i = 0; i < 3; ++i)
    {
        int j = (i + 1) % 3;

        glass_edge_init(
            &edges[i],
            vx[i], vy[i],
            vx[j], vy[j],
            start_y);
    }

    for (y = start_y; y < end_y; ++y)
    {
        int32_t left = INT32_MAX;
        int32_t right = INT32_MIN;

        int intersections = 0;

        int x_start;
        int x_end;

        float scan_y = (float)y + 0.5f;

        for (i = 0; i < 3; ++i)
        {
            GlassRasterEdge *edge = &edges[i];

            if (!edge->active || y < edge->y_start || y >= edge->y_end)
                continue;

            if (edge->x < left)
                left = edge->x;

            if (edge->x > right)
                right = edge->x;

            ++intersections;
        }

        if (intersections >= 2)
        {
            x_start = glass_edge_ceil(left - GLASS_EDGE_ONE / 2);
            x_end = glass_edge_ceil(right - GLASS_EDGE_ONE / 2);

            if (x_start < 0)
                x_start = 0;

            if (x_end > GLASS_WIDTH)
                x_end = GLASS_WIDTH;

            if (x_start < x_end)
            {
                uint8_t *pixel = dst + (uint32_t)y * GLASS_WIDTH + x_start;

                int count = x_end - x_start;

                if (!textured)
                {
                    while (count-- > 0)
                        *pixel++ = color;
                }
                else
                {
                    float dx = ((float)x_start + 0.5f) - (source_cx + offset_x);
                    float dy = scan_y - (source_cy + offset_y);

                    float source_x = source_cx + dx * c + dy * s;
                    float source_y = source_cy - dx * s + dy * c;

                    if (g_glass.backend == SIMD_AVX2)
                    {
#if defined(__GNUC__) || defined(__clang__)
                        glass_avx2_sample_span(
                            pixel,
                            g_glass.snapshot_memory,
                            count,
                            source_x,
                            source_y,
                            c,
                            s);
#else
                        while (count-- > 0)
                        {
                            if (source_x >= 0.0f && source_x < (float)GLASS_WIDTH && source_y >= 0.0f && source_y < (float)GLASS_HEIGHT)
                            {
                                int ix = (int)source_x;
                                int iy = (int)source_y;

                                *pixel = g_glass.snapshot_memory[(uint32_t)iy * GLASS_WIDTH + (uint32_t)ix];
                            }

                            ++pixel;
                            source_x += c;
                            source_y -= s;
                        }
#endif
                    }
                    else
                    {
                        while (count-- > 0)
                        {
                            if (source_x >= 0.0f && source_x < (float)GLASS_WIDTH && source_y >= 0.0f && source_y < (float)GLASS_HEIGHT)
                            {
                                int ix = (int)source_x;
                                int iy = (int)source_y;

                                *pixel = g_glass.snapshot_memory[(uint32_t)iy * GLASS_WIDTH + (uint32_t)ix];
                            }

                            ++pixel;
                            source_x += c;
                            source_y -= s;
                        }
                    }
                }
            }
        }

        for (i = 0; i < 3; ++i)
        {
            if (edges[i].active)
                edges[i].x += edges[i].dx;
        }
    }
}
//END rasterization machinery

static float glass_edge_light(int x0, int y0, int x1, int y1)
{
    float dx = (float)(x1 - x0);
    float dy = (float)(y1 - y0);

    float length = Q_sqrt(dx * dx + dy * dy);

    float nx;
    float ny;

    if (length < 0.001f)
        return 0.0f;

    nx = -dy / length;
    ny =  dx / length;

    return nx * 0.6f + ny * -0.8f;
}

static void glass_draw_edge(
    uint8_t *dst,
    int x0,
    int y0,
    int x1,
    int y1,
    uint32_t index)
{
    float light;

    int dx;
    int dy;

    int ox;
    int oy;

    int hx0;
    int hy0;
    int hx1;
    int hy1;

    uint8_t main_color;

    light = glass_edge_light(x0, y0, x1, y1);

    dx = x1 - x0;
    dy = y1 - y0;

    ox = (dy > 0) - (dy < 0);
    oy = (dx < 0) - (dx > 0);

    if (light < -0.2f)
    {
        glass_draw_line(
            dst,
            x0 + ox,
            y0 + oy,
            x1 + ox,
            y1 + oy,
            g_glass.shadow_color);
    }

    if (light > 0.45f)
        main_color = g_glass.highlight_color;
    else if (light < -0.25f)
        main_color = g_glass.shadow_color;
    else
        main_color = g_glass.edge_color;

    glass_draw_line(
        dst,
        x0, y0,
        x1, y1,
        main_color);

    if (light > 0.55f && ((index & 1u) == 0u))
    {
        hx0 = x0 + dx / 5;
        hy0 = y0 + dy / 5;

        hx1 = x0 + dx / 2;
        hy1 = y0 + dy / 2;

        glass_draw_line(
            dst,
            hx0, hy0,
            hx1, hy1,
            g_glass.highlight_color);
    }
}

static void glass_draw_shard(
    uint8_t *dst,
    const GlassShard *shard,
    uint32_t index)
{
    float vx[GLASS_MAX_VERTICES];
    float vy[GLASS_MAX_VERTICES];

    float shadow_x[GLASS_MAX_VERTICES];
    float shadow_y[GLASS_MAX_VERTICES];

    int x[GLASS_MAX_VERTICES];
    int y[GLASS_MAX_VERTICES];

    uint32_t i;

    glass_transform_shard(shard, vx, vy);

    for (i = 0; i < shard->vertex_count; ++i)
    {
        x[i] = (int)vx[i];
        y[i] = (int)vy[i];

        shadow_x[i] = vx[i] + 1.0f;
        shadow_y[i] = vy[i] + 2.0f;
    }

    for (i = 1; i + 1u < shard->vertex_count; ++i)
    {
        float sx[3] = { shadow_x[0], shadow_x[i], shadow_x[i + 1u] };
        float sy[3] = { shadow_y[0], shadow_y[i], shadow_y[i + 1u] };

        glass_raster_triangle(dst, sx, sy, shard, false, g_glass.shadow_color);
    }

    for (i = 1; i + 1u < shard->vertex_count; ++i)
    {
        float tx[3] = { vx[0], vx[i], vx[i + 1u] };
        float ty[3] = { vy[0], vy[i], vy[i + 1u] };

        glass_raster_triangle(dst, tx, ty, shard, true, 0);
    }

    for (i = 0; i < shard->vertex_count; ++i)
    {
        uint32_t next = (i + 1u) % shard->vertex_count;

        glass_draw_edge(
            dst,
            x[i], y[i],
            x[next], y[next],
            index + i);
    }
}

static void glass_copy_background(const Surface *src)
{
    if (src->pitch == GLASS_WIDTH)
    {
        simd_memcpy(
            g_glass.output_memory,
            src->pixels,
            GLASS_PIXELS);

        return;
    }

    {
        uint32_t y;

        for (y = 0; y < GLASS_HEIGHT; ++y)
        {
            simd_memcpy(
                g_glass.output_memory + y * GLASS_WIDTH,
                src->pixels + y * src->pitch,
                GLASS_WIDTH);
        }
    }
}

const Surface *glass_render(const Surface *background)
{
    uint32_t i;

    if (background == NULL || background->pixels == NULL)
        return NULL;

    if (!g_glass.initialized || !g_glass.active)
        return background;

    if (background->width != GLASS_WIDTH || background->height != GLASS_HEIGHT || background->pitch < GLASS_WIDTH)
        return background;

    glass_copy_background(background);

    for (i = 0; i < GLASS_SHARD_COUNT; ++i)
    {
        if (g_glass.shards[i].active)
            glass_draw_shard(g_glass.output_memory, &g_glass.shards[i], i);
    }

    return &g_glass.output;
}

bool glass_is_active(void)
{
    return g_glass.initialized && g_glass.active;
}

// Getter
void glass_enable(bool enabled)
{
    g_glass.enabled = enabled;

    if (!enabled)
        g_glass.active = false;
}

bool glass_is_enabled(void)
{
    return g_glass.initialized && g_glass.enabled;
}
