
// audio.c  generic audio API

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "audio.h"
#include "audio_backend.h"

bool g_audio_enabled = true;

static int g_volume[AUDIO_BUS_COUNT] =
{
    255,
    255
};

static int clamp_volume(int volume)
{
    if (volume < 0)
        return 0;

    if (volume > 255)
        return 255;

    return volume;
}

static bool g_audio_initialized = false;

bool audio_init(void)
{
    if (g_audio_initialized)
        return true;

    if (!audio_backend_init())
        return false;

    audio_backend_set_volume(
        AUDIO_BUS_SFX,
        g_volume[AUDIO_BUS_SFX]);

    audio_backend_set_volume(
        AUDIO_BUS_MUSIC,
        g_volume[AUDIO_BUS_MUSIC]);

    g_audio_initialized = true;

    return true;
}

void audio_shutdown(void)
{
    if (!g_audio_initialized)
        return;

    audio_backend_shutdown();

    g_audio_initialized = false;
}

bool audio_backend_has_sound(const char* name)
{
    return audio_backend_preload_sound(name);
}

bool audio_backend_has_music(const char* name)
{
    return audio_backend_preload_music(name);
}

/* ---------------------------------------------------------
 * SFX
 * --------------------------------------------------------- */

void audio_play_sound(const char* name)
{
    AudioParams params;

    if (!g_audio_enabled) return;

    params.volume = 255;
    params.pan = 0;

    audio_backend_play_sound(name, &params);
}

void audio_play_sound_ex(const char* name, const AudioParams* params)
{
    AudioParams default_params;

    if (!g_audio_enabled) return;

    if (!params)
    {
        default_params.volume = 255;
        default_params.pan = 0;
        params = &default_params;
    }

    audio_backend_play_sound(name, params);
}

void audio_play_sound_looping(const char* name)
{
    if (!g_audio_enabled) return;
    audio_backend_play_sound_looping(name);
}

void audio_stop_sound(const char* name)
{
    audio_backend_stop_sound(name);
}

/* ---------------------------------------------------------
 * Music
 * --------------------------------------------------------- */

void audio_play_music(const char* name)
{
    if (!g_audio_enabled) return;

    audio_backend_play_music(name, AUDIO_PLAY_ONCE);
}

void audio_play_music_looping(const char* name)
{
    if (!g_audio_enabled) return;

    audio_backend_play_music(name, AUDIO_PLAY_LOOP);
}

void audio_stop_music(void)
{
    audio_backend_stop_music();
}

/* ---------------------------------------------------------
 * Volume
 * --------------------------------------------------------- */

void audio_set_volume(
    AudioBus bus,
    int volume)
{
    if (bus < 0 || bus >= AUDIO_BUS_COUNT)
        return;

    volume = clamp_volume(volume);

    g_volume[bus] = volume;

    audio_backend_set_volume(
        bus,
        volume
    );
}

int audio_get_volume(
    AudioBus bus)
{
    if (bus < 0 || bus >= AUDIO_BUS_COUNT)
        return 0;

    return g_volume[bus];
}

// RuntimeConfig
int audio_volume_steps_to_255(int steps)
{
    if (steps < 0)
        steps = 0;

    if (steps > 4)
        steps = 4;

    return (steps * 255) / 4;
}

