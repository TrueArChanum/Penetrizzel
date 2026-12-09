
// input.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

//TODO clean up this mess; TODO remove input_backend.h & input_backend_penetrizzel.c

#include "input.h"
#include "input_backend.h"

#include <string.h>

InputState g_input;

static bool g_initialized = false;

#define INPUT_INITIAL_REPEAT_DELAY 200u
#define INPUT_REPEAT_INTERVAL       16u

static uint32_t g_repeat_next[INPUT_BUTTON_COUNT];

static bool g_quit_requested;


InputDirection input_direction(void)
{
    bool up =
    input_down(INPUT_BUTTON_UP) ||
    input_down(INPUT_BUTTON_W);

    bool down =
    input_down(INPUT_BUTTON_DOWN) ||
    input_down(INPUT_BUTTON_S);

    bool left =
    input_down(INPUT_BUTTON_LEFT) ||
    input_down(INPUT_BUTTON_A_KEY);

    bool right =
    input_down(INPUT_BUTTON_RIGHT) ||
    input_down(INPUT_BUTTON_D);

    if (up && left)
        return INPUT_DIRECTION_UP_LEFT;

    if (up && right)
        return INPUT_DIRECTION_UP_RIGHT;

    if (down && left)
        return INPUT_DIRECTION_DOWN_LEFT;

    if (down && right)
        return INPUT_DIRECTION_DOWN_RIGHT;

    if (up)
        return INPUT_DIRECTION_UP;

    if (down)
        return INPUT_DIRECTION_DOWN;

    if (left)
        return INPUT_DIRECTION_LEFT;

    if (right)
        return INPUT_DIRECTION_RIGHT;

    return INPUT_DIRECTION_NONE;
}


static void update_button(
    InputButton button,
    bool down,
    uint32_t now,
    bool repeat_enabled)
{
    InputButtonState* state;

    if (button < 0 || button >= INPUT_BUTTON_COUNT)
        return;

    state = &g_input.buttons[button];

    state->pressed  = false;
    state->released = false;
    state->repeated = false;

    if (down && !state->down)
    {
        state->pressed = true;

        if (repeat_enabled)
            g_repeat_next[button] =
                now + INPUT_INITIAL_REPEAT_DELAY;
        else
            g_repeat_next[button] = 0;
    }
    else if (!down && state->down)
    {
        state->released = true;
        g_repeat_next[button] = 0;
    }

    state->down = down;

    if (repeat_enabled &&
        down &&
        g_repeat_next[button] != 0 &&
        now >= g_repeat_next[button])
    {
        state->pressed = true;
        state->repeated = true;

        g_repeat_next[button] =
            now + INPUT_REPEAT_INTERVAL;
    }

    if (!down)
        g_repeat_next[button] = 0;
}


static void update_button_no_repeat(
    InputButton button,
    bool down)
{
    InputButtonState* state;

    if (button < 0 || button >= INPUT_BUTTON_COUNT)
        return;

    state = &g_input.buttons[button];

    state->pressed  = false;
    state->released = false;
    state->repeated = false;

    if (down && !state->down)
        state->pressed = true;
    else if (!down && state->down)
        state->released = true;

    state->down = down;
}


bool input_init(void)
{
    memset(&g_input, 0, sizeof(g_input));
    memset(g_repeat_next, 0, sizeof(g_repeat_next));

    if (!input_backend_init())  return false;

    {
        InputBackendState raw;

        memset(&raw, 0, sizeof(raw));

        g_input.mouse.x = raw.mouse_x;
        g_input.mouse.y = raw.mouse_y;
        g_input.mouse.dx = 0;
        g_input.mouse.dy = 0;
        g_input.mouse.present = raw.mouse_present;

        g_input.mouse.left =
        raw.buttons[INPUT_BUTTON_MOUSE_LEFT];

        g_input.mouse.middle =
        raw.buttons[INPUT_BUTTON_MOUSE_MIDDLE];

        g_input.mouse.right =
        raw.buttons[INPUT_BUTTON_MOUSE_RIGHT];
    }

    g_initialized = true;

    return true;

}

void input_shutdown(void)
{
    input_backend_shutdown();

    memset(&g_input, 0, sizeof(g_input));
    memset(g_repeat_next, 0, sizeof(g_repeat_next));

    g_initialized = false;
}

void input_update(void)
{
    InputBackendState raw;
    uint32_t now;

    if (!g_initialized)
        return;

    memset(&raw, 0, sizeof(raw));

    update_button_no_repeat(
        INPUT_BUTTON_UP,
        raw.buttons[INPUT_BUTTON_UP]);

    update_button_no_repeat(
        INPUT_BUTTON_DOWN,
        raw.buttons[INPUT_BUTTON_DOWN]);

    update_button_no_repeat(
        INPUT_BUTTON_LEFT,
        raw.buttons[INPUT_BUTTON_LEFT]);

    update_button_no_repeat(
        INPUT_BUTTON_RIGHT,
        raw.buttons[INPUT_BUTTON_RIGHT]);


    update_button(
        INPUT_BUTTON_A,
        raw.buttons[INPUT_BUTTON_A],
        now,
        true);

    update_button(
        INPUT_BUTTON_B,
        raw.buttons[INPUT_BUTTON_B],
        now,
        true);

    update_button(
        INPUT_BUTTON_C,
        raw.buttons[INPUT_BUTTON_C],
        now,
        true);

    update_button(
        INPUT_BUTTON_START,
        raw.buttons[INPUT_BUTTON_START],
        now,
        true);


    update_button(
        INPUT_BUTTON_X,
        raw.buttons[INPUT_BUTTON_X],
        now,
        true);

    update_button(
        INPUT_BUTTON_Y,
        raw.buttons[INPUT_BUTTON_Y],
        now,
        true);

    update_button(
        INPUT_BUTTON_Z,
        raw.buttons[INPUT_BUTTON_Z],
        now,
        true);

    update_button(
        INPUT_BUTTON_MODE,
        raw.buttons[INPUT_BUTTON_MODE],
        now,
        true);

    update_button(
        INPUT_BUTTON_ESCAPE,
        raw.buttons[INPUT_BUTTON_ESCAPE],
        now,
        true);

    update_button(
        INPUT_BUTTON_CONFIRM,
        raw.buttons[INPUT_BUTTON_CONFIRM],
        now,
        true);

    update_button(
        INPUT_BUTTON_CANCEL,
        raw.buttons[INPUT_BUTTON_CANCEL],
        now,
        true);

    update_button(
        INPUT_BUTTON_SPACE,
        raw.buttons[INPUT_BUTTON_SPACE],
        now,
        true);

    update_button(
        INPUT_BUTTON_ENTER,
        raw.buttons[INPUT_BUTTON_ENTER],
        now,
        true);

    update_button(
        INPUT_BUTTON_BACKSPACE,
        raw.buttons[INPUT_BUTTON_BACKSPACE],
        now,
        true);


    update_button(
        INPUT_BUTTON_F1,
        raw.buttons[INPUT_BUTTON_F1],
        now,
        true);

    update_button(
        INPUT_BUTTON_F2,
        raw.buttons[INPUT_BUTTON_F2],
        now,
        true);

    update_button(
        INPUT_BUTTON_F3,
        raw.buttons[INPUT_BUTTON_F3],
        now,
        true);

    update_button(
        INPUT_BUTTON_F4,
        raw.buttons[INPUT_BUTTON_F4],
        now,
        true);

    update_button(
        INPUT_BUTTON_F5,
        raw.buttons[INPUT_BUTTON_F5],
        now,
        true);

    update_button(
        INPUT_BUTTON_F6,
        raw.buttons[INPUT_BUTTON_F6],
        now,
        true);

    update_button(
        INPUT_BUTTON_F7,
        raw.buttons[INPUT_BUTTON_F7],
        now,
        true);

    update_button(
        INPUT_BUTTON_F8,
        raw.buttons[INPUT_BUTTON_F8],
        now,
        true);

    update_button(
        INPUT_BUTTON_F9,
        raw.buttons[INPUT_BUTTON_F9],
        now,
        true);

    update_button_no_repeat(
        INPUT_BUTTON_W,
        raw.buttons[INPUT_BUTTON_W]);

    update_button_no_repeat(
        INPUT_BUTTON_A_KEY,
        raw.buttons[INPUT_BUTTON_A_KEY]);

    update_button_no_repeat(
        INPUT_BUTTON_S,
        raw.buttons[INPUT_BUTTON_S]);

    update_button_no_repeat(
        INPUT_BUTTON_D,
        raw.buttons[INPUT_BUTTON_D]);

    update_button(
        INPUT_BUTTON_0,
        raw.buttons[INPUT_BUTTON_0],
        now,
        true);

    update_button(
        INPUT_BUTTON_1,
        raw.buttons[INPUT_BUTTON_1],
        now,
        true);

    update_button(
        INPUT_BUTTON_2,
        raw.buttons[INPUT_BUTTON_2],
        now,
        true);

    update_button(
        INPUT_BUTTON_3,
        raw.buttons[INPUT_BUTTON_3],
        now,
        true);

    update_button(
        INPUT_BUTTON_4,
        raw.buttons[INPUT_BUTTON_4],
        now,
        true);

    update_button(
        INPUT_BUTTON_5,
        raw.buttons[INPUT_BUTTON_5],
        now,
        true);

    update_button(
        INPUT_BUTTON_6,
        raw.buttons[INPUT_BUTTON_6],
        now,
        true);

    update_button(
        INPUT_BUTTON_7,
        raw.buttons[INPUT_BUTTON_7],
        now,
        true);

    update_button(
        INPUT_BUTTON_8,
        raw.buttons[INPUT_BUTTON_8],
        now,
        true);

    update_button(
        INPUT_BUTTON_9,
        raw.buttons[INPUT_BUTTON_9],
        now,
        true);

    g_input.mouse.dx =
        raw.mouse_x - g_input.mouse.x;

    g_input.mouse.dy =
        raw.mouse_y - g_input.mouse.y;

    g_input.mouse.x = raw.mouse_x;
    g_input.mouse.y = raw.mouse_y;

    g_input.mouse.left =
        raw.buttons[INPUT_BUTTON_MOUSE_LEFT];

    g_input.mouse.middle =
        raw.buttons[INPUT_BUTTON_MOUSE_MIDDLE];

    g_input.mouse.right =
        raw.buttons[INPUT_BUTTON_MOUSE_RIGHT];


    update_button_no_repeat(
        INPUT_BUTTON_MOUSE_LEFT,
        g_input.mouse.left);

    update_button_no_repeat(
        INPUT_BUTTON_MOUSE_MIDDLE,
        g_input.mouse.middle);

    update_button_no_repeat(
        INPUT_BUTTON_MOUSE_RIGHT,
        g_input.mouse.right);

    memcpy(
        g_input.text,
        raw.text,
        sizeof(g_input.text));

    g_input.text_length =
        raw.text_length;

    g_quit_requested = raw.quit_requested;
}

void input_text_start(void)
{
    input_backend_text_start();
}

void input_text_stop(void)
{
    input_backend_text_stop();
}

void input_text_clear(void)
{
    g_input.text_length = 0;
    g_input.text[0] = '\0';
}

bool input_quit_requested(void)
{
    return g_quit_requested;
}

bool input_down(InputButton button)
{
    if (button < 0 || button >= INPUT_BUTTON_COUNT)
        return false;

    return g_input.buttons[button].down;
}


bool input_pressed(InputButton button)
{
    if (button < 0 || button >= INPUT_BUTTON_COUNT)
        return false;

    return g_input.buttons[button].pressed;
}


bool input_released(InputButton button)
{
    if (button < 0 || button >= INPUT_BUTTON_COUNT)
        return false;

    return g_input.buttons[button].released;
}


bool input_repeated(InputButton button)
{
    if (button < 0 || button >= INPUT_BUTTON_COUNT)
        return false;

    return g_input.buttons[button].repeated;
}

int input_mouse_x(void)
{
    return g_input.mouse.x;
}


int input_mouse_y(void)
{
    return g_input.mouse.y;
}


int input_mouse_dx(void)
{
    return g_input.mouse.dx;
}


int input_mouse_dy(void)
{
    return g_input.mouse.dy;
}


bool input_mouse_left(void)
{
    return g_input.mouse.left;
}


bool input_mouse_right(void)
{
    return g_input.mouse.right;
}

bool input_mouse_middle(void)
{
    return g_input.mouse.middle;
}

int input_get_text(char* out, int out_size)
{
    int count;

    if (!out || out_size <= 0)
        return 0;

    count = g_input.text_length;

    if (count >= out_size)
        count = out_size - 1;

    if (count > 0)
        memcpy(out, g_input.text, (size_t)count);

    out[count] = '\0';

    return count;
}

const InputState* input_get_state(void)
{
    return &g_input;
}

bool input_mouse_present(void)
{
    return g_input.mouse.present;
}
