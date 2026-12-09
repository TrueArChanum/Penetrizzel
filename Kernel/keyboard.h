
// keyboard.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef KEYBOARD_H
#define KEYBOARD_H

#include <stdbool.h>
#include <stdint.h>

#include "xHCI.h"   // for XHCI_HID_KEYBOARD_REPORT  TODO ugly; refactor.

// Logical keyboard keys.
// These represent keys, not their PS/2 scancodes.
typedef enum
{
    KEY_NONE = 0,

    KEY_A,
    KEY_B,
    KEY_C,
    KEY_D,
    KEY_E,
    KEY_F,
    KEY_G,
    KEY_H,
    KEY_I,
    KEY_J,
    KEY_K,
    KEY_L,
    KEY_M,
    KEY_N,
    KEY_O,
    KEY_P,
    KEY_Q,
    KEY_R,
    KEY_S,
    KEY_T,
    KEY_U,
    KEY_V,
    KEY_W,
    KEY_X,
    KEY_Y,
    KEY_Z,

    KEY_0,
    KEY_1,
    KEY_2,
    KEY_3,
    KEY_4,
    KEY_5,
    KEY_6,
    KEY_7,
    KEY_8,
    KEY_9,

    KEY_SPACE,

    KEY_MINUS,
    KEY_EQUAL,

    KEY_LEFT_BRACKET,
    KEY_RIGHT_BRACKET,

    KEY_SEMICOLON,
    KEY_APOSTROPHE,

    KEY_COMMA,
    KEY_PERIOD,
    KEY_SLASH,

    KEY_BACKSLASH,

    KEY_ENTER,
    KEY_BACKSPACE,
    KEY_TAB,
    KEY_ESCAPE,

    KEY_F1,
    KEY_F2,
    KEY_F3,
    KEY_F4,
    KEY_F5,
    KEY_F6,
    KEY_F7,
    KEY_F8,
    KEY_F9,
    // TODO...

    KEY_SHIFT,
    KEY_CTRL,
    KEY_ALT,

    KEY_UP,
    KEY_DOWN,
    KEY_LEFT,
    KEY_RIGHT,

    KEY_HOME,
    KEY_END,
    KEY_DELETE,

    KEY_COUNT

} KeyCode;

typedef struct
{
    KeyCode key;

    bool pressed;

    bool shift;
    bool ctrl;
    bool alt;

} KeyEvent;

// Keyboard driver.
void keyboard_init(void);
void irq1_handler_c(void);

// Event interface.
// Returns true when an event was available.
bool keyboard_pop_event(KeyEvent *event);

bool keyboard_is_down(KeyCode key);

// 8042 recovery workaround.
void keyboard_controller_recover(void);

// HID
void keyboard_process_hid_report(
    const XHCI_HID_KEYBOARD_REPORT *report
);

// for USB-KBD-repeat
void keyboard_update(void);

#endif
