
// input_backend.h  TODO remove?

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef INPUT_BACKEND_H
#define INPUT_BACKEND_H

#include <stdbool.h>
#include <stdint.h>

#include "input.h"


/*
 * ---------------------------------------------------------
 * Backend state
 * ---------------------------------------------------------
 *
 * This represents one frame of raw/logical input for the
 * primary player.
 *
 * The backend owns hardware/OS translation.
 * input.c owns transitions and repeat handling.
 */

typedef struct
{
    bool buttons[INPUT_BUTTON_COUNT];


    /*
     * Mouse.
     *
     * On platforms without a mouse:
     *
     *     mouse_present == false
     *     mouse_x/y == 0
     *     mouse buttons == false
     */

    int mouse_x;
    int mouse_y;

    bool mouse_present;


    /*
     * Text generated during this frame.
     *
     * On platforms without text input:
     *
     *     text_length == 0
     *     text[0] == '\0'
     */

    char text[64];
    int text_length;


    /*
     * Platform/application quit event.
     *
     * SDL can generate this.
     * Genesis normally cannot.
     */

    bool quit_requested;

} InputBackendState;


/*
 * ---------------------------------------------------------
 * Lifecycle
 * ---------------------------------------------------------
 */

bool input_backend_init(void);

void input_backend_shutdown(void);


/*
 * ---------------------------------------------------------
 * Per-frame update
 * ---------------------------------------------------------
 *
 * The backend must completely populate state every call.
 */

void input_backend_update(
    InputBackendState* state,
    uint32_t now_ms);


/*
 * ---------------------------------------------------------
 * Optional text input
 * ---------------------------------------------------------
 *
 * SDL uses these.
 * Genesis implementations may simply do nothing.
 */

void input_backend_text_start(void);

void input_backend_text_stop(void);

#endif
