
// CRT_shader.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef CRT_SHADER_H
#define CRT_SHADER_H

#include <stdint.h>
#include <stdbool.h>

#include "surface.h"

#define CRT_WIDTH FB_WIDTH
#define CRT_HEIGHT FB_HEIGHT
#define CRT_PIXELS (CRT_WIDTH * CRT_HEIGHT)

// 1 = normal CRT post-process, 0 = bypass CRT post-process. CRT collapse remains available in either mode.
#ifndef CRT_SHADER_ENABLE
#define CRT_SHADER_ENABLE 1
#endif

// 🎨 Chromatic-aberration; NOTE: AKA "I cannot read stuff anymore" -> TODO improve!
// 1 = enable chromatic aberration, 0 = use the same source pixel for RGB. When disabled, the CRT hot path collapses the three palette lookups into one.
#ifndef CRT_CHROMATIC_ABERRATION
#define CRT_CHROMATIC_ABERRATION 0
#endif


typedef struct
{
    uint8_t r;
    uint8_t g;
    uint8_t b;
} CRTColor;

typedef struct
{
    Surface work;
    CRTColor palette[256];
    uint8_t quantize_lut[8 * 8 * 8];
    bool palette_valid;
    bool initialized;
    bool crt_enabled;
    bool collapse_active;
    uint32_t frame;
    float time;
    float collapse_progress;    // TODO collapse shader could be a bit prettier...
} CRTShader;

extern CRTShader g_crt;

bool crt_init(void);
void crt_set_palette(const uint8_t *palette_rgb);
void crt_reset(void);
void crt_update_time(float time);
void crt_start_collapse(void);
bool crt_update_collapse(float dt);
bool crt_is_collapsing(void);
void crt_apply(const Surface *source, Surface *destination);
void crt_apply_collapse(const Surface *source, Surface *destination, float progress);

void crt_enable(bool enabled);
bool crt_is_enabled(void);

void crt_shutdown(void);

#endif
