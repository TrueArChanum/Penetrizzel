
// timer.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

// public/platform-neutral API

#pragma once

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint32_t ticks_ms;
    float delta_s;
} TimerFrame;

bool timer_init(void);
void timer_shutdown(void);

void timer_begin_frame(void);

const TimerFrame* timer_get_frame(void);

uint32_t timer_ticks_ms(void);
float timer_delta_seconds(void);

void timer_wait_vblank(void);


/*
                 timer.h
                    │
          ┌─────────┴─────────┐
          │                   │
     timer_sdl.c         timer_genesis.c
          │                   │
    SDL_GetTicks()        VBlank counter
    SDL_Delay()           VBlank wait
*/
