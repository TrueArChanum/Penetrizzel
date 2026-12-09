
// audio_backend.h  backend contract

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#pragma once

#include "audio.h"

bool audio_backend_init(void);
void audio_backend_shutdown(void);

bool audio_backend_preload_sound(const char* name);

bool audio_backend_preload_music(const char* name);

void audio_backend_play_sound(
    const char* name,
    const AudioParams* params
);

void audio_backend_play_sound_looping(
    const char* name
);

void audio_backend_stop_sound(
    const char* name
);

void audio_backend_play_music(
    const char* name,
    AudioPlayMode mode
);

void audio_backend_stop_music(void);

void audio_backend_set_volume(
    AudioBus bus,
    int volume
);


// audio_hda.c
bool audio_hda_init(void);
void audio_hda_shutdown(void);
bool audio_hda_activate(void);
void audio_hda_deactivate(void);

void audio_hda_play_sound(
    const char *name,
    const AudioParams *params);

void audio_hda_stop_sound(
    const char *name);

void audio_hda_set_volume(
    AudioBus bus,
    int volume);


// audio_backend.c
bool audio_backend_activate(void);
void audio_backend_deactivate(void);




//OLD code
#if CHESS_ACTIVE
// audio_penetrizzel.c
bool audio_penetrizzel_init(void);
void audio_penetrizzel_shutdown(void);

void audio_penetrizzel_play_sound(
    const char *name,
    const AudioParams *params);

void audio_penetrizzel_stop_sound(
    const char *name);

void audio_penetrizzel_set_volume(
    AudioBus bus,
    int volume);
#endif
