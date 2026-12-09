
// mouse.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef MOUSE_H
#define MOUSE_H

#include "xHCI.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct
{
    int32_t x;
    int32_t y;

    int32_t dx;
    int32_t dy;

    bool left;
    bool right;
    bool middle;

    bool left_pressed;
    bool left_released;

} MouseState;

void mouse_init(void);

void irq12_handler_c(void);

void mouse_get_state(MouseState *state);

int32_t mouse_get_x(void);
int32_t mouse_get_y(void);

bool mouse_left_down(void);

// Consume the one-shot left-button press event. Returns true once for each newly detected left-button press.
bool mouse_consume_left_press(void);
bool mouse_consume_left_release(void);

// HID
void mouse_process_hid_report(
    const XHCI_HID_MOUSE_REPORT *report
);

#endif
