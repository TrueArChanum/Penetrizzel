
// audio.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

/*
                    C99 GAME
                       │
                       │ audio.h
                       ▼
                ┌──────────────┐
                │   audio.c    │
                │ generic state│
                └──────┬───────┘
                       │
                 audio_backend.h
                       │
             ┌─────────┴─────────┐
             ▼                   ▼
       audio_sdl.c         audio_genesis.cpp
             │                   │
        SDL_mixer          Genesis sound driver
             │                   │
             ▼             YM2612 / PSG / Z80
             │                   │
             ▼                   ▼
             PC              Mega Drive
*/

// TODO later
/*
Genesis backend API, C++ adapter:

#include "audio_backend.h"

bool audio_backend_init(void)
{
return genesis_audio_init();
}

void audio_backend_shutdown(void)
{
genesis_audio_shutdown();
}

bool audio_backend_preload_sound(
    const char* name,
const char* path)
{
return genesis_audio_register_sfx(
    name,
path
);
}

bool audio_backend_preload_music(
    const char* name,
const char* path)
{
return genesis_audio_register_music(
    name,
path
);
}

void audio_backend_play_sound(
    const char* name,
const AudioParams* params)
{
genesis_audio_play_sfx(
    name,
params
);
}

void audio_backend_play_sound_looping(
    const char* name)
    {
    genesis_audio_play_sfx_looping(name);
    }

    void audio_backend_stop_sound(
        const char* name)
        {
        genesis_audio_stop_sfx(name);
        }

        void audio_backend_play_music(
            const char* name,
AudioPlayMode mode)
{
genesis_audio_play_music(
    name,
mode == AUDIO_PLAY_LOOP
);
}

void audio_backend_stop_music(void)
{
genesis_audio_stop_music();
}

void audio_backend_set_volume(
    AudioBus bus,
int volume)
{
genesis_audio_set_volume(
    bus,
volume
);
}

*/

// audio.h  for Chess game

#pragma once

#include <stdbool.h>

typedef enum
{
    AUDIO_BUS_SFX = 0,
    AUDIO_BUS_MUSIC,

    AUDIO_BUS_COUNT
} AudioBus;

typedef enum
{
    AUDIO_PLAY_ONCE = 0,
    AUDIO_PLAY_LOOP
} AudioPlayMode;

typedef struct
{
    int volume;     /* 0..255 */
    int pan;        /* -255 = left, 0 = center, +255 = right */
} AudioParams;

extern bool g_audio_enabled;

/* Lifecycle */

bool audio_init(void);
void audio_shutdown(void);


/* Logical asset registration */

bool audio_backend_has_sound(const char* name);

bool audio_backend_has_music(const char* name);


/* SFX */

void audio_play_sound(const char* name);

void audio_play_sound_ex(
    const char* name,
    const AudioParams* params
);

void audio_play_sound_looping(
    const char* name
);

void audio_stop_sound(
    const char* name
);


/* Music */

void audio_play_music(
    const char* name
);

void audio_play_music_looping(
    const char* name
);

void audio_stop_music(void);


/* Volume */

void audio_set_volume(
    AudioBus bus,
    int volume
);

int audio_get_volume(
    AudioBus bus
);

// RuntimeConfig
int audio_volume_steps_to_255(int steps);

// Penetrizzel Stuff
void audio_penetrizzel_set_enabled(
    bool enabled);

void audio_penetrizzel_update(void);
