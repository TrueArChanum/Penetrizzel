
// speaker.c    AKA Earbleeder2000

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include <stdint.h>
#include "speaker.h"
#include "cpu.h"
#include "pit.h"

static volatile uint8_t  g_speaker_active = 0;
static volatile uint32_t g_speaker_end_tick = 0;

void speaker_enable(uint32_t frequency)
{
    uint32_t divisor;
    uint8_t value;

    if (frequency == 0) return;

    // Convert requested frequency to the nearest PIT channel-2 divisor.
    divisor = (PIT_BASE_FREQUENCY + (frequency / 2u)) / frequency;

    if (divisor == 0)       divisor = 1;
    if (divisor > 0xFFFFu)  divisor = 0xFFFFu;

    cpu_out8(0x43, 0xB6);
    cpu_out8(0x42, (uint8_t)(divisor & 0xFFu));
    cpu_out8(0x42, (uint8_t)(divisor >> 8));

    value = cpu_in8(0x61);
    value |= 0x03;

    cpu_out8(0x61, value);
}

void speaker_disable(void)
{
    uint8_t value = cpu_in8(0x61);

    value &= (uint8_t)~0x03;

    cpu_out8(0x61, value);

    g_speaker_active = 0;
}

void speaker_play(uint32_t frequency, uint32_t duration_ticks)
{
    if (frequency == 0 || duration_ticks == 0)  return;

    speaker_enable(frequency);

    g_speaker_end_tick = g_ticks + duration_ticks;
    g_speaker_active = 1;
}

void speaker_update(void)
{
    if (!g_speaker_active)    return;

    if ((int32_t)(g_ticks - g_speaker_end_tick) >= 0)
    {
        speaker_disable();
    }
}

void speaker_set_frequency(uint32_t frequency)
{
    uint32_t divisor;
    uint8_t value;

    if (frequency == 0u) return;

    divisor = (PIT_BASE_FREQUENCY + (frequency / 2u)) / frequency;
    if (divisor == 0u) divisor = 1u;
    if (divisor > 0xFFFFu) divisor = 0xFFFFu;

    cpu_out8(0x43, 0xB6);
    cpu_out8(0x42, (uint8_t)(divisor & 0xFFu));
    cpu_out8(0x42, (uint8_t)(divisor >> 8));

    value = cpu_in8(0x61);
    value |= 0x03;
    cpu_out8(0x61, value);

    g_speaker_active = 0;
}

// Public Sound API
size_t g_current_source = INVALID_AUDIO_SOURCE;
// Current position in the manual-weight schedule. This is persistent, so channel 0 cannot permanently monopolize the speaker just because it happens to be checked first.
size_t g_schedule_cursor = 0;

uint32_t g_source_frames_remaining = 0;

uint32_t g_current_frequency = 0;
// Number of frames for which all sources have been absent.
uint32_t g_idle_grace_frames = 0;

bool g_enabled = true;

bool earbleeder_init(void)
{
    g_enabled = true;

    g_schedule_cursor = 0;
    g_current_source = INVALID_AUDIO_SOURCE;
    g_source_frames_remaining = 0;
    g_current_frequency = 0;
    g_idle_grace_frames = 0;

    speaker_disable();

    return true;
}

void earbleeder_set_enabled(bool enabled)
{
    g_enabled = enabled;

    if (!enabled)
    {
        g_current_source = INVALID_AUDIO_SOURCE;
        g_source_frames_remaining = 0;
        g_current_frequency = 0;
        g_idle_grace_frames = 0;
        g_schedule_cursor = 0;

        speaker_disable();
    }
}

bool earbleeder_is_enabled(void)
{
    return g_enabled;
}

void earbleeder_shutdown(void)
{
    speaker_disable();
}
