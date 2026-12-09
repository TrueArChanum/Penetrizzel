
// performance.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef PERFORMANCE_H
#define PERFORMANCE_H

#include <stdint.h>
#include <stdbool.h>

void performance_init(void);

void performance_frame_begin(void);
void performance_frame_end(void);

void performance_draw_hud(void);

// API
void performance_set_enabled(bool enabled);
void performance_toggle(void);
bool performance_is_enabled(void);

#endif
