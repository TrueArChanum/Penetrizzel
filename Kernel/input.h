
// input.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

//TODO cleanup this mess!

#ifndef INPUT_H
#define INPUT_H

#include <stdbool.h>
#include <stdint.h>


typedef enum
{
    INPUT_DIRECTION_NONE = 0,

    INPUT_DIRECTION_UP,
    INPUT_DIRECTION_DOWN,
    INPUT_DIRECTION_LEFT,
    INPUT_DIRECTION_RIGHT,

    INPUT_DIRECTION_UP_LEFT,
    INPUT_DIRECTION_UP_RIGHT,
    INPUT_DIRECTION_DOWN_LEFT,
    INPUT_DIRECTION_DOWN_RIGHT

} InputDirection;

typedef enum
{
    INPUT_BUTTON_UP = 0,
    INPUT_BUTTON_DOWN,
    INPUT_BUTTON_LEFT,
    INPUT_BUTTON_RIGHT,

    INPUT_BUTTON_A,
    INPUT_BUTTON_B,
    INPUT_BUTTON_C,
    INPUT_BUTTON_START,

    INPUT_BUTTON_X,
    INPUT_BUTTON_Y,
    INPUT_BUTTON_Z,
    INPUT_BUTTON_MODE,

    INPUT_BUTTON_MOUSE_LEFT,
    INPUT_BUTTON_MOUSE_MIDDLE,
    INPUT_BUTTON_MOUSE_RIGHT,

    INPUT_BUTTON_ESCAPE,
    INPUT_BUTTON_CONFIRM,
    INPUT_BUTTON_CANCEL,

    INPUT_BUTTON_SPACE,
    INPUT_BUTTON_ENTER,
    INPUT_BUTTON_BACKSPACE,

    INPUT_BUTTON_F1,
    INPUT_BUTTON_F2,
    INPUT_BUTTON_F3,
    INPUT_BUTTON_F4,
    INPUT_BUTTON_F5,
    INPUT_BUTTON_F6,
    INPUT_BUTTON_F7,
    INPUT_BUTTON_F8,
    INPUT_BUTTON_F9,

    INPUT_BUTTON_W,
    INPUT_BUTTON_A_KEY, // wtf is that name? xD
    INPUT_BUTTON_S,
    INPUT_BUTTON_D,

    INPUT_BUTTON_0,
    INPUT_BUTTON_1,
    INPUT_BUTTON_2,
    INPUT_BUTTON_3,
    INPUT_BUTTON_4,
    INPUT_BUTTON_5,
    INPUT_BUTTON_6,
    INPUT_BUTTON_7,
    INPUT_BUTTON_8,
    INPUT_BUTTON_9,

    INPUT_BUTTON_COUNT

} InputButton;

typedef struct
{
    bool down;
    bool pressed;
    bool released;
    bool repeated;

} InputButtonState;

typedef struct
{
    int x;
    int y;

    int dx;
    int dy;

    bool present;

    bool left;
    bool middle;
    bool right;

} InputMouseState;

typedef struct
{
    InputButtonState buttons[INPUT_BUTTON_COUNT];

    InputMouseState mouse;

    char text[64];
    int text_length;

} InputState;

bool input_init(void);
void input_shutdown(void);

void input_update(void);

const InputState* input_get_state(void);

bool input_down(InputButton button);
bool input_pressed(InputButton button);
bool input_released(InputButton button);
bool input_repeated(InputButton button);

InputDirection input_direction(void);

int input_mouse_x(void);
int input_mouse_y(void);

int input_mouse_dx(void);
int input_mouse_dy(void);

bool input_mouse_left(void);
bool input_mouse_middle(void);
bool input_mouse_right(void);

bool input_mouse_present(void);

int input_get_text(char* out, int out_size);

void input_text_start(void);
void input_text_stop(void);
void input_text_clear(void);

void input_pno_text_event(uint32_t codepoint);

bool input_quit_requested(void);

#endif
