
// audio_backend.c      //TODO

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "audio_backend.h"
#include "audio.h"
#include "kernel.h"

#define CHESS_ACTIVE 0  //old implementation before we had PNO.

typedef enum
{
    AUDIO_BACKEND_NONE,
    AUDIO_BACKEND_HDA,
    AUDIO_BACKEND_PENETRIZZEL
} AudioBackendType;

static AudioBackendType g_backend = AUDIO_BACKEND_NONE;



bool audio_backend_activate(void)
{
    if (g_backend != AUDIO_BACKEND_HDA)
        return false;

    return audio_hda_activate();
}

void audio_backend_deactivate(void)
{
    if (g_backend == AUDIO_BACKEND_HDA)
        audio_hda_deactivate();
}

bool audio_backend_init(void)
{
    #if !BLASTMASTER_ENABLED
    if (audio_hda_init())
    {
        g_backend = AUDIO_BACKEND_HDA;
        return true;
    }
    #endif

    g_backend = AUDIO_BACKEND_NONE;
    return false;
}






//TODO old code...
/*
bool audio_backend_init(void)
{
    if (audio_hda_init())
    {
        g_backend = AUDIO_BACKEND_HDA;
        return true;
    }

    #if CHESS_ACTIVE
    if (audio_penetrizzel_init())   // old, CHESS PNO does not use audio_penetrizzel_init anymore...
    {
        g_backend = AUDIO_BACKEND_PENETRIZZEL;
        return true;
    }
    #endif

    g_backend = AUDIO_BACKEND_NONE;
    return false;
}*/


void audio_backend_play_sound(
    const char *name,
    const AudioParams *params)
{
    switch (g_backend)
    {
        case AUDIO_BACKEND_HDA:
            audio_hda_play_sound(name, params);
            break;

        #if CHESS_ACTIVE
        case AUDIO_BACKEND_PENETRIZZEL:
            audio_penetrizzel_play_sound(name, params);
            break;
        #endif

        default:
            break;
    }
}

void audio_backend_stop_sound(
    const char *name)
{
    switch (g_backend)
    {
        case AUDIO_BACKEND_HDA:
            audio_hda_stop_sound(name);
            break;

        #if CHESS_ACTIVE
        case AUDIO_BACKEND_PENETRIZZEL:
            audio_penetrizzel_stop_sound(name);
            break;
        #endif

        default:
            break;
    }
}

void audio_backend_shutdown(void)
{
    switch (g_backend)
    {
        case AUDIO_BACKEND_HDA:
            audio_hda_shutdown();
            break;

        #if CHESS_ACTIVE
        case AUDIO_BACKEND_PENETRIZZEL:
            audio_penetrizzel_shutdown();
            break;
        #endif

        default:
            break;
    }

    g_backend = AUDIO_BACKEND_NONE;
}

