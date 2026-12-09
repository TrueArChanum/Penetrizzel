
// GLASS_shader.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef GLASS_SHADER_H
#define GLASS_SHADER_H

#include <stdint.h>
#include <stdbool.h>

#include "SIMD.h"
#include "surface.h"

#define GLASS_WIDTH     FB_WIDTH
#define GLASS_HEIGHT    FB_HEIGHT
#define GLASS_PIXELS    (GLASS_WIDTH * GLASS_HEIGHT)

#define GLASS_SHARD_COUNT   24u
#define GLASS_MAX_VERTICES  32u
#define GLASS_FP_SHIFT      16
#define GLASS_FP_ONE        65536

#define GLASS_DURATION      1.35f


typedef struct
{
    int32_t x;
    int32_t y;
} GlassFixedVec2;

typedef struct
{
    GlassFixedVec2 position;
    GlassFixedVec2 velocity;

    GlassFixedVec2 original[GLASS_MAX_VERTICES];

    uint32_t vertex_count;

    float angle;
    float angular_velocity;

    float cx;
    float cy;

    bool active;

    float cos_angle;
    float sin_angle;
    float radius;

} GlassShard;

typedef struct
{
    SIMD_Level backend;

    uint8_t *snapshot_memory;
    uint8_t *output_memory;

    Surface snapshot;
    Surface output;

    GlassShard shards[GLASS_SHARD_COUNT];

    int32_t impact_x;
    int32_t impact_y;

    uint32_t random_seed;
    uint32_t frame;

    float elapsed;

    uint8_t shadow_color;
    uint8_t edge_color;
    uint8_t highlight_color;

    bool initialized;
    bool enabled;

    // for console.c
    bool active;

} GLASSShader;

extern GLASSShader g_glass;

bool glass_init(void);
void glass_shutdown(void);

bool glass_start(const Surface *source);

void glass_update(float dt);

const Surface *glass_render(const Surface *background);

bool glass_is_active(void);

// Getter
void glass_enable(bool enabled);
bool glass_is_enabled(void);

#endif
