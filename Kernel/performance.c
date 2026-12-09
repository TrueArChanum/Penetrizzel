
// performance.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include <stdint.h>

#include "performance.h"
#include "console.h"
#include "pit.h"
#include "renderer.h"
#include "backbuffer.h"

#define PERFORMANCE_HUD_X           254
#define PERFORMANCE_HUD_Y           4
#define PERFORMANCE_HUD_WIDTH       64
#define PERFORMANCE_HUD_HEIGHT      48

typedef struct
{
    uint32_t lo;
    uint32_t hi;
} Tsc64;

typedef struct
{
    uint32_t fps;
    uint32_t cpu_percent;
    uint32_t tsc_mhz;
    uint32_t work_mcycles;

    uint32_t pit_percent;

} PerformanceStats;                         // represents measured data

static bool g_performance_enabled = false;  // represents configuration/state

static PerformanceStats g_stats;

static Tsc64 g_stats_start;
static uint32_t g_stats_start_tick;

static Tsc64 g_work_cycles;

static uint32_t g_frame_count;
static uint32_t g_pit_work;

static uint16_t g_pit_frame_start;
static Tsc64 g_tsc_frame_start;

//BEGIN TSC
static inline Tsc64 rdtsc64(void)
{
    Tsc64 t;

    // NOTE: RDTSC is not a serialization barrier
    __asm__ volatile ("rdtsc" : "=a"(t.lo), "=d"(t.hi));

    return t;
}

static inline Tsc64 tsc_sub(Tsc64 a, Tsc64 b)
{
    Tsc64 r;

    r.lo = a.lo - b.lo;
    r.hi = a.hi - b.hi;

    if (a.lo < b.lo)    --r.hi;

    return r;
}

static inline uint32_t tsc_to_millions(Tsc64 t)
{
    uint32_t result;

    // 2^32 / 1,000,000 = 4294.967296
    result = t.lo / 1000000u;

    if (t.hi != 0)
    {
        result += t.hi * 4294u;
        result += (t.hi * 967296u) / 1000000u;
    }

    return result;
}
//END TSC

void performance_init(void)
{
    g_performance_enabled = false;

    g_stats.fps = 0;
    g_stats.cpu_percent = 0;
    g_stats.tsc_mhz = 0;
    g_stats.work_mcycles = 0;
    g_stats.pit_percent = 0;

    g_stats_start.lo = 0;
    g_stats_start.hi = 0;

    g_stats_start_tick = 0;

    g_work_cycles.lo = 0;
    g_work_cycles.hi = 0;

    g_frame_count = 0;
    g_pit_work = 0;

    g_stats_start = rdtsc64();
    g_stats_start_tick = g_ticks;
}

void performance_frame_begin(void)
{
    if (!g_performance_enabled) return;

    g_pit_frame_start = pit_read_counter();
    g_tsc_frame_start = rdtsc64();
}

void performance_frame_end(void)
{

    if (!g_performance_enabled) return;

    Tsc64 end = rdtsc64();
    uint16_t pit_end = pit_read_counter();

    Tsc64 frame_cycles = tsc_sub(end, g_tsc_frame_start);

    uint32_t old_lo = g_work_cycles.lo;

    g_work_cycles.lo += frame_cycles.lo;

    if (g_work_cycles.lo < old_lo)  ++g_work_cycles.hi;

    g_work_cycles.hi += frame_cycles.hi;

    ++g_frame_count;

    g_pit_work += pit_elapsed(g_pit_frame_start, pit_end);


    uint32_t window_ticks = pit_get_fps_target();

    if ((uint32_t)(g_ticks - g_stats_start_tick) >= window_ticks)
    {
        Tsc64 elapsed_cycles = tsc_sub(end, g_stats_start);

        uint32_t elapsed_m = tsc_to_millions(elapsed_cycles);
        uint32_t work_mcycles = tsc_to_millions(g_work_cycles);

        if (elapsed_m != 0)
        {
            g_stats.cpu_percent = (work_mcycles * 100u) / elapsed_m;

            if (g_stats.cpu_percent > 100u)
                g_stats.cpu_percent = 100u;
        }
        else
        {
            g_stats.cpu_percent = 0;
        }

        g_stats.tsc_mhz = elapsed_m;
        g_stats.work_mcycles = work_mcycles;

        uint32_t pit_total = window_ticks * PIT_TICK_DIVISOR;

        if (pit_total != 0)
        {
            g_stats.pit_percent = (g_pit_work * 100u) / pit_total;

            if (g_stats.pit_percent > 100u)
                g_stats.pit_percent = 100u;
        }
        else
        {
            g_stats.pit_percent = 0;
        }

        g_stats.fps = g_frame_count;

        // Start next measurement window.
        g_stats_start = end;
        g_stats_start_tick = g_ticks;

        g_work_cycles.lo = 0;
        g_work_cycles.hi = 0;

        g_pit_work = 0;
        g_frame_count = 0;
    }
}

void performance_draw_hud(void)
{
    if (!g_performance_enabled) return;

    clear_back_buffer_rect(
        PERFORMANCE_HUD_X,
        PERFORMANCE_HUD_Y,
        PERFORMANCE_HUD_WIDTH,
        PERFORMANCE_HUD_HEIGHT,
        CONSOLE_BG_COLOR
    );
                    // Screen coords: x, y
    renderer_draw_text(&g_renderer, 256, 8, "FPS",                  CONSOLE_TEXT_COLOR);
    renderer_draw_uint(&g_renderer, 292, 8, g_stats.fps,            CONSOLE_TEXT_COLOR);
    renderer_draw_text(&g_renderer, 256, 16, "CPU",                 CONSOLE_TEXT_COLOR);
    renderer_draw_uint(&g_renderer, 292, 16, g_stats.cpu_percent,   CONSOLE_TEXT_COLOR);

    renderer_draw_text(&g_renderer, 256, 24, "TSC",                 CONSOLE_TEXT_COLOR);
    renderer_draw_uint(&g_renderer, 284, 24, g_stats.tsc_mhz,       CONSOLE_TEXT_COLOR);

    renderer_draw_text(&g_renderer, 256, 32, "WRK",                 CONSOLE_TEXT_COLOR);
    renderer_draw_uint(&g_renderer, 284, 32, g_stats.work_mcycles,  CONSOLE_TEXT_COLOR);

    renderer_draw_text(&g_renderer, 256, 40, "PIT",                 CONSOLE_TEXT_COLOR);
    renderer_draw_uint(&g_renderer, 284, 40, g_stats.pit_percent,   CONSOLE_TEXT_COLOR);
}
//BEGIN API

void performance_set_enabled(bool enabled)
{
    g_performance_enabled = enabled;

    if (enabled)
    {
        // Start a fresh measurement window.
        g_stats_start = rdtsc64();
        g_stats_start_tick = g_ticks;

        g_work_cycles.lo = 0;
        g_work_cycles.hi = 0;

        g_frame_count = 0;
        g_pit_work = 0;
    }
    else
    {
        g_stats.fps = 0;
        g_stats.cpu_percent = 0;
        g_stats.tsc_mhz = 0;
        g_stats.work_mcycles = 0;
        g_stats.pit_percent = 0;
    }
}

void performance_toggle(void)
{
    performance_set_enabled(!g_performance_enabled);
}

bool performance_is_enabled(void)
{
    return g_performance_enabled;
}

//END API
