
// speaker.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef SPEAKER_H
#define SPEAKER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void speaker_enable(uint32_t frequency);
void speaker_disable(void);
void speaker_play(uint32_t frequency, uint32_t duration_ticks);
void speaker_update(void);
void speaker_set_frequency(uint32_t frequency);

//Global API,... ye.. not so pretty...
#define INVALID_AUDIO_SOURCE ((size_t)-1)

bool earbleeder_init(void);
void earbleeder_set_enabled(bool enabled);
bool earbleeder_is_enabled(void);
void earbleeder_shutdown(void);

extern size_t g_current_source;
extern size_t g_schedule_cursor;
extern uint32_t g_source_frames_remaining;
extern uint32_t g_current_frequency;
extern uint32_t g_idle_grace_frames;
extern bool g_enabled;

#endif

