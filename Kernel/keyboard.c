
// keyboard.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include <stddef.h>
#include <stdint.h>

#include "keyboard.h"
#include "USB.h"
#include "cpu.h"
#include "i8042.h"
#include "pit.h"

#define KEYBOARD_EVENT_QUEUE_SIZE 32    // 31 usable slots, cause "standard one-empty-slot ring-buffer technique"

static volatile bool keyboard_key_down[KEY_COUNT];

static volatile KeyEvent keyboard_event_queue[KEYBOARD_EVENT_QUEUE_SIZE];

static volatile uint32_t keyboard_event_read = 0;
static volatile uint32_t keyboard_event_write = 0;

static uint8_t keyboard_discard_bytes = 0;

static bool keyboard_extended = false;

static bool keyboard_shift_down = false;
static bool keyboard_ctrl_down = false;
static bool keyboard_alt_down = false;

// HID state
static uint8_t keyboard_hid_previous_modifiers = 0;
static uint8_t keyboard_hid_previous_keys[6];

static bool keyboard_use_usb = false;

// KBD repeat for USB; after ~600 ms; 25 repeats/sec
#define KEYBOARD_REPEAT_DELAY_MS     600u
#define KEYBOARD_REPEAT_HZ            25u

typedef struct
{
    bool active;
    bool repeating;

    uint32_t last_tick;
    uint32_t accumulator;

} KeyboardRepeatState;

static KeyboardRepeatState keyboard_repeat[KEY_COUNT];


static void keyboard_clear_state(void)
{
    for (uint32_t i = 0; i < KEY_COUNT; ++i)    keyboard_key_down[i] = false;
}

static void keyboard_set_key_state(KeyCode key, bool down)
{
    if (key <= KEY_NONE)    return;
    if (key >= KEY_COUNT)   return;

    keyboard_key_down[key] = down;
}

bool keyboard_is_down(KeyCode key)
{
    if (key <= KEY_NONE)    return false;
    if (key >= KEY_COUNT)   return false;

    return keyboard_key_down[key];
}

static void keyboard_push_event(KeyCode key, bool pressed)
{
    uint32_t next_write = (keyboard_event_write + 1) % KEYBOARD_EVENT_QUEUE_SIZE;

    // Queue full. For now, silently discard the newest event. Later we could add an overflow counter.
    if (next_write == keyboard_event_read)  return;

    keyboard_event_queue[keyboard_event_write].key = key;
    keyboard_event_queue[keyboard_event_write].pressed = pressed;
    keyboard_event_queue[keyboard_event_write].shift = keyboard_shift_down;
    keyboard_event_queue[keyboard_event_write].ctrl = keyboard_ctrl_down;
    keyboard_event_queue[keyboard_event_write].alt = keyboard_alt_down;

    keyboard_event_write = next_write;
}

bool keyboard_pop_event(KeyEvent *event)
{
    if (event == NULL)  return false;
    if (keyboard_event_read == keyboard_event_write) return false;

    event->key      = keyboard_event_queue[keyboard_event_read].key;
    event->pressed  = keyboard_event_queue[keyboard_event_read].pressed;
    event->shift    = keyboard_event_queue[keyboard_event_read].shift;
    event->ctrl     = keyboard_event_queue[keyboard_event_read].ctrl;
    event->alt      = keyboard_event_queue[keyboard_event_read].alt;

    keyboard_event_read =
    (keyboard_event_read + 1) % KEYBOARD_EVENT_QUEUE_SIZE;

    return true;
}

static KeyCode keyboard_scancode_to_key(uint8_t make)
{
    switch (make)
    {
        case 0x1E: return KEY_A;
        case 0x30: return KEY_B;
        case 0x2E: return KEY_C;
        case 0x20: return KEY_D;
        case 0x12: return KEY_E;
        case 0x21: return KEY_F;
        case 0x22: return KEY_G;
        case 0x23: return KEY_H;
        case 0x17: return KEY_I;
        case 0x24: return KEY_J;
        case 0x25: return KEY_K;
        case 0x26: return KEY_L;
        case 0x32: return KEY_M;
        case 0x31: return KEY_N;
        case 0x18: return KEY_O;
        case 0x19: return KEY_P;
        case 0x10: return KEY_Q;
        case 0x13: return KEY_R;
        case 0x1F: return KEY_S;
        case 0x14: return KEY_T;
        case 0x16: return KEY_U;
        case 0x2F: return KEY_V;
        case 0x11: return KEY_W;
        case 0x2D: return KEY_X;
        case 0x15: return KEY_Y;
        case 0x2C: return KEY_Z;

        case 0x0B: return KEY_0;
        case 0x02: return KEY_1;
        case 0x03: return KEY_2;
        case 0x04: return KEY_3;
        case 0x05: return KEY_4;
        case 0x06: return KEY_5;
        case 0x07: return KEY_6;
        case 0x08: return KEY_7;
        case 0x09: return KEY_8;
        case 0x0A: return KEY_9;

        case 0x39: return KEY_SPACE;

        case 0x0C: return KEY_MINUS;
        case 0x0D: return KEY_EQUAL;

        case 0x1A: return KEY_LEFT_BRACKET;
        case 0x1B: return KEY_RIGHT_BRACKET;

        case 0x27: return KEY_SEMICOLON;
        case 0x28: return KEY_APOSTROPHE;

        case 0x2B: return KEY_BACKSLASH;

        case 0x33: return KEY_COMMA;
        case 0x34: return KEY_PERIOD;
        case 0x35: return KEY_SLASH;

        case 0x1C: return KEY_ENTER;
        case 0x0E: return KEY_BACKSPACE;
        case 0x0F: return KEY_TAB;
        case 0x01: return KEY_ESCAPE;

        case 0x3B: return KEY_F1;
        case 0x3C: return KEY_F2;
        case 0x3D: return KEY_F3;
        case 0x3E: return KEY_F4;
        case 0x3F: return KEY_F5;
        case 0x40: return KEY_F6;
        case 0x41: return KEY_F7;
        case 0x42: return KEY_F8;
        case 0x43: return KEY_F9;

        case 0x2A:
        case 0x36:
            return KEY_SHIFT;

        case 0x1D:
            return KEY_CTRL;

        case 0x38:
            return KEY_ALT;

        default:
            return KEY_NONE;
    }
}

static KeyCode keyboard_extended_scancode_to_key(uint8_t make)
{
    switch (make)
    {
        case 0x48: return KEY_UP;
        case 0x50: return KEY_DOWN;
        case 0x4B: return KEY_LEFT;
        case 0x4D: return KEY_RIGHT;

        case 0x47: return KEY_HOME;
        case 0x4F: return KEY_END;
        case 0x53: return KEY_DELETE;

        default:
            return KEY_NONE;
    }
}

static bool keyboard_controller_init(void)
{
    return true;
}

void keyboard_init(void)
{
    keyboard_clear_state();

    keyboard_event_read = 0;
    keyboard_event_write = 0;

    keyboard_extended = false;
    keyboard_discard_bytes = 0;

    keyboard_shift_down = false;
    keyboard_ctrl_down = false;
    keyboard_alt_down = false;

    keyboard_hid_previous_modifiers = 0;

    for (uint32_t i = 0; i < 6u; ++i)
        keyboard_hid_previous_keys[i] = 0;

    /*
     * xHCI/USB keyboard takes precedence when present.
     *
     * In that case we do NOT initialize or touch the PS/2 keyboard.
     */
    keyboard_use_usb = usb_keyboard_present();

    if (!keyboard_use_usb)
    {
        (void)keyboard_controller_init();
    }

    // KBD repeat
    for (uint32_t i = 0; i < KEY_COUNT; ++i)
    {
        keyboard_repeat[i].active = false;
        keyboard_repeat[i].repeating = false;
        keyboard_repeat[i].last_tick = 0;
        keyboard_repeat[i].accumulator = 0;
    }
}

static void keyboard_process_byte(uint8_t code)
{
    if (keyboard_use_usb)   return;

    // Discard the remainder of an unsupported E1 sequence.
    if (keyboard_discard_bytes != 0)
    {
        --keyboard_discard_bytes;
        return;
    }

    // Set-1 Pause sequence:    E1 1D 45 E1 9D C5
    if (code == 0xE1)
    {
        keyboard_extended = false;
        keyboard_discard_bytes = 5;
        return;
    }

    // Extended Set-1 key.
    if (code == 0xE0)
    {
        keyboard_extended = true;
        return;
    }

    bool released = (code & 0x80u) != 0;
    uint8_t make = code & 0x7Fu;

    KeyCode key;

    if (keyboard_extended)
    {
        key = keyboard_extended_scancode_to_key(make);
        keyboard_extended = false;
    }
    else
    {
        key = keyboard_scancode_to_key(make);
    }

    if (key == KEY_NONE)    return;

    bool pressed = !released;

    if (key == KEY_SHIFT)
    {
        keyboard_shift_down = pressed;
    }
    else if (key == KEY_CTRL)
    {
        keyboard_ctrl_down = pressed;
    }
    else if (key == KEY_ALT)
    {
        keyboard_alt_down = pressed;
    }

    keyboard_set_key_state(key, pressed);
    keyboard_push_event(key, pressed);
}

void irq1_handler_c(void)
{
    if (keyboard_use_usb)   return;

    keyboard_process_byte(cpu_in8(I8042_DATA));
}

// HID usage conversion
static KeyCode keyboard_hid_usage_to_key(uint8_t usage)
{
    if (usage >= 0x04 && usage <= 0x1D)
        return (KeyCode)(KEY_A + (usage - 0x04));

    if (usage >= 0x1E && usage <= 0x27)
    {
        static const KeyCode numbers[10] =
        {
            KEY_1,
            KEY_2,
            KEY_3,
            KEY_4,
            KEY_5,
            KEY_6,
            KEY_7,
            KEY_8,
            KEY_9,
            KEY_0
        };

        return numbers[usage - 0x1E];
    }

    switch (usage)
    {
        case 0x28: return KEY_ENTER;
        case 0x29: return KEY_ESCAPE;
        case 0x2A: return KEY_BACKSPACE;
        case 0x2B: return KEY_TAB;
        case 0x2C: return KEY_SPACE;
        case 0x2D: return KEY_MINUS;
        case 0x2E: return KEY_EQUAL;
        case 0x2F: return KEY_LEFT_BRACKET;
        case 0x30: return KEY_RIGHT_BRACKET;
        case 0x31: return KEY_BACKSLASH;
        case 0x33: return KEY_SEMICOLON;
        case 0x34: return KEY_APOSTROPHE;
        case 0x36: return KEY_COMMA;
        case 0x37: return KEY_PERIOD;
        case 0x38: return KEY_SLASH;

        case 0x3A: return KEY_F1;
        case 0x3B: return KEY_F2;
        case 0x3C: return KEY_F3;
        case 0x3D: return KEY_F4;
        case 0x3E: return KEY_F5;
        case 0x3F: return KEY_F6;
        case 0x40: return KEY_F7;
        case 0x41: return KEY_F8;
        case 0x42: return KEY_F9;

        case 0x4A: return KEY_HOME;
        case 0x4C: return KEY_DELETE;
        case 0x4D: return KEY_END;
        case 0x4F: return KEY_RIGHT;
        case 0x50: return KEY_LEFT;
        case 0x51: return KEY_DOWN;
        case 0x52: return KEY_UP;

        default:
            return KEY_NONE;
    }
}

static bool keyboard_hid_report_contains(
    const XHCI_HID_KEYBOARD_REPORT *report,
    uint8_t usage
)
{
    uint32_t i;

    if (report == NULL)
        return false;

    if (usage == 0)
        return false;

    for (i = 0; i < 6u; ++i)
    {
        if (report->keys[i] == usage)
            return true;
    }

    return false;
}

//BEGIN KBD repeat
static bool keyboard_key_can_repeat(KeyCode key)
{
    switch (key)
    {
        case KEY_F1:
        case KEY_F2:
        case KEY_F3:
        case KEY_F4:
        case KEY_F5:
        case KEY_F6:
        case KEY_F7:
        case KEY_F8:
        case KEY_F9:
            return false;

        case KEY_SHIFT:
        case KEY_CTRL:
        case KEY_ALT:
            return false;

        default:
            return true;
    }
}

static void keyboard_repeat_begin(KeyCode key)
{
    if (key <= KEY_NONE || key >= KEY_COUNT)    return;
    if (!keyboard_key_can_repeat(key))          return;

    keyboard_repeat[key].active = true;
    keyboard_repeat[key].repeating = false;
    keyboard_repeat[key].last_tick = g_ticks;
    keyboard_repeat[key].accumulator = 0;
}

static void keyboard_repeat_end(KeyCode key)
{
    if (key <= KEY_NONE || key >= KEY_COUNT)    return;

    keyboard_repeat[key].active = false;
    keyboard_repeat[key].repeating = false;
    keyboard_repeat[key].accumulator = 0;
}

void keyboard_update(void)
{
    if (!keyboard_use_usb) return;

    uint32_t tick_hz = pit_get_fps_target();

    if (tick_hz == 0u) return;

    for (uint32_t i = 0; i < KEY_COUNT; ++i)
    {
        KeyCode key = (KeyCode)i;
        KeyboardRepeatState *state;
        uint32_t elapsed;

        if (!keyboard_repeat[i].active)
            continue;

        if (!keyboard_is_down(key))
        {
            keyboard_repeat_end(key);
            continue;
        }

        state = &keyboard_repeat[i];

        elapsed = g_ticks - state->last_tick;

        if (elapsed == 0)
            continue;

        state->last_tick = g_ticks;

        if (!state->repeating)
        {
            state->accumulator += elapsed;

            uint32_t repeat_delay_ticks;

            repeat_delay_ticks = (KEYBOARD_REPEAT_DELAY_MS * tick_hz + 999u) / 1000u;   // pit.h -> FPS_TARGET_MAX = 1000u.

            if (state->accumulator < repeat_delay_ticks)
                continue;

            state->accumulator -= repeat_delay_ticks;
            state->repeating = true;
            state->accumulator = 0;

            keyboard_push_event(key, true);
            continue;
        }

        state->accumulator += elapsed * KEYBOARD_REPEAT_HZ;

        while (state->accumulator >= tick_hz)
        {
            state->accumulator -= tick_hz;
            keyboard_push_event(key, true);
        }
    }
}
//END KBD repeat

void keyboard_process_hid_report(
    const XHCI_HID_KEYBOARD_REPORT *report
)
{
    uint8_t current_modifiers;
    uint8_t previous_modifiers;

    uint32_t i;

    if (!keyboard_use_usb)  return;
    if (report == NULL)     return;

    current_modifiers = report->modifiers;
    previous_modifiers = keyboard_hid_previous_modifiers;

    if ((current_modifiers & 0x22u) != (previous_modifiers & 0x22u))
    {
        bool down = (current_modifiers & 0x22u) != 0;

        keyboard_shift_down = down;
        keyboard_set_key_state(KEY_SHIFT, down);
        keyboard_push_event(KEY_SHIFT, down);
    }

    if ((current_modifiers & 0x11u) != (previous_modifiers & 0x11u))
    {
        bool down = (current_modifiers & 0x11u) != 0;

        keyboard_ctrl_down = down;
        keyboard_set_key_state(KEY_CTRL, down);
        keyboard_push_event(KEY_CTRL, down);
    }

    if ((current_modifiers & 0x44u) != (previous_modifiers & 0x44u))
    {
        bool down = (current_modifiers & 0x44u) != 0;

        keyboard_alt_down = down;
        keyboard_set_key_state(KEY_ALT, down);
        keyboard_push_event(KEY_ALT, down);
    }

    for (i = 0; i < 6u; ++i)
    {
        uint8_t usage;
        KeyCode key;
        bool was_down;

        usage = keyboard_hid_previous_keys[i];

        if (usage == 0) continue;

        if (keyboard_hid_report_contains(report, usage))    continue;

        key = keyboard_hid_usage_to_key(usage);

        if (key == KEY_NONE)  continue;

        keyboard_repeat_end(key);

        was_down = keyboard_is_down(key);

        if (!was_down)  continue;

        keyboard_set_key_state(key, false);
        keyboard_push_event(key, false);
    }

    for (i = 0; i < 6u; ++i)
    {
        uint8_t usage;
        KeyCode key;
        bool is_down;

        usage = report->keys[i];

        if (usage == 0) continue;

        if (usage >= 0x01u && usage <= 0x03u)   continue;

        key = keyboard_hid_usage_to_key(usage);

        if (key == KEY_NONE)    continue;

        is_down = keyboard_is_down(key);

        if (is_down)    continue;

        keyboard_set_key_state(key, true);
        keyboard_push_event(key, true);
        keyboard_repeat_begin(key);
    }

    for (i = 0; i < 6u; ++i)
        keyboard_hid_previous_keys[i] = report->keys[i];

    keyboard_hid_previous_modifiers = current_modifiers;
}
