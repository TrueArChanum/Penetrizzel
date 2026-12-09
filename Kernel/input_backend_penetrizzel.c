
// input_backend_penetrizzel.c  TODO remove?

/* NOTE: For USB:

USB HID report
      ↓
keyboard_process_hid_report()
      ↓
keyboard_set_key_state(KEY_A, true)
      ↓
keyboard_is_down(KEY_A)
      ↓
Penetrizzel input backend
      ↓
detect A transition
      ↓
'a'
      ↓
state->text
      ↓
input_update()
      ↓
g_input.text
      ↓
FEN

  NOTE: For PS/2:

PS/2 scancode
      ↓
keyboard_process_byte()
      ↓
keyboard_set_key_state(KEY_A, true)
      ↓
keyboard_is_down(KEY_A)
      ↓
same exact path...

                    GAME
                      │
                      ▼
                 input.h
                      │
                      ▼
                  input.c
                      │
                      ▼
             input_backend.h
                 /          \
                /            \
               ▼              ▼
         SDL backend    Penetrizzel backend
              │                │
        SDL_TEXTINPUT     keyboard_is_down()
              │                │
              ▼                ▼
           text chars      text conversion
                \              /
                 \            /
                  ▼          ▼
                  InputState
                      │
                      ▼
                     FEN

*/

#include "input_backend.h"

#include "keyboard.h"
#include "mouse.h"

#include <stddef.h>
#include <string.h>

static bool g_text_input_active = false;

static bool g_text_key_previous[KEY_COUNT];


static bool key_down(KeyCode key)
{
    return keyboard_is_down(key);
}


bool input_backend_init(void)
{
    memset(
        g_text_key_previous,
        0,
        sizeof(g_text_key_previous));

    g_text_input_active = false;

    return true;
}


void input_backend_shutdown(void)
{
    g_text_input_active = false;

    memset(
        g_text_key_previous,
        0,
        sizeof(g_text_key_previous));
}


void input_backend_text_start(void)
{
    uint32_t i;

    g_text_input_active = true;

    /*
     * Snapshot current state.
     *
     * Do not treat a key that was already held when
     * text input started as newly typed text.
     */
    for (i = 0; i < KEY_COUNT; ++i)
    {
        g_text_key_previous[i] =
            keyboard_is_down((KeyCode)i);
    }
}


void input_backend_text_stop(void)
{
    g_text_input_active = false;

    memset(
        g_text_key_previous,
        0,
        sizeof(g_text_key_previous));
}


static char keycode_to_text(
    KeyCode key,
    bool shift)
{
    if (key >= KEY_A && key <= KEY_Z)
    {
        char c =
            (char)('a' + (key - KEY_A));

        if (shift)
            c = (char)(c - 'a' + 'A');

        return c;
    }

    if (key >= KEY_0 && key <= KEY_9)
    {
        if (!shift)
        {
            return (char)(
                '0' + (key - KEY_0));
        }

        /*
         * Normal US keyboard number-row symbols.
         */
        switch (key)
        {
            case KEY_1: return '!';
            case KEY_2: return '@';
            case KEY_3: return '#';
            case KEY_4: return '$';
            case KEY_5: return '%';
            case KEY_6: return '^';
            case KEY_7: return '&';
            case KEY_8: return '*';
            case KEY_9: return '(';
            case KEY_0: return ')';

            default:
                return '\0';
        }
    }

    switch (key)
    {
        case KEY_SPACE:
            return ' ';

        case KEY_MINUS:
            return shift ? '_' : '-';

        case KEY_EQUAL:
            return shift ? '+' : '=';

        case KEY_LEFT_BRACKET:
            return shift ? '{' : '[';

        case KEY_RIGHT_BRACKET:
            return shift ? '}' : ']';

        case KEY_SEMICOLON:
            return shift ? ':' : ';';

        case KEY_APOSTROPHE:
            return shift ? '"' : '\'';

        case KEY_COMMA:
            return shift ? '<' : ',';

        case KEY_PERIOD:
            return shift ? '>' : '.';

        case KEY_SLASH:
            return shift ? '?' : '/';

        case KEY_BACKSLASH:
            return shift ? '|' : '\\';

        default:
            return '\0';
    }
}


static void text_append_char(
    InputBackendState *state,
    char c)
{
    if (state == NULL)
        return;

    if (c == '\0')
        return;

    if (state->text_length >=
        (int)sizeof(state->text) - 1)
        return;

    state->text[state->text_length++] = c;
    state->text[state->text_length] = '\0';
}


void input_backend_update(
    InputBackendState *state,
    uint32_t now_ms)
{
    MouseState mouse;

    (void)now_ms;

    if (state == NULL)
        return;


    /*
     * ---------------------------------------------------------
     * BUTTON INPUT
     * ---------------------------------------------------------
     */

    state->buttons[INPUT_BUTTON_UP] =
        key_down(KEY_UP);

    state->buttons[INPUT_BUTTON_DOWN] =
        key_down(KEY_DOWN);

    state->buttons[INPUT_BUTTON_LEFT] =
        key_down(KEY_LEFT);

    state->buttons[INPUT_BUTTON_RIGHT] =
        key_down(KEY_RIGHT);

    state->buttons[INPUT_BUTTON_W] =
        key_down(KEY_W);

    state->buttons[INPUT_BUTTON_A_KEY] =
        key_down(KEY_A);

    state->buttons[INPUT_BUTTON_S] =
        key_down(KEY_S);

    state->buttons[INPUT_BUTTON_D] =
        key_down(KEY_D);

    state->buttons[INPUT_BUTTON_ESCAPE] =
        key_down(KEY_ESCAPE);

    state->buttons[INPUT_BUTTON_ENTER] =
        key_down(KEY_ENTER);

    state->buttons[INPUT_BUTTON_CONFIRM] =
        key_down(KEY_ENTER);

    state->buttons[INPUT_BUTTON_CANCEL] =
        key_down(KEY_ESCAPE);

    state->buttons[INPUT_BUTTON_SPACE] =
        key_down(KEY_SPACE);

    state->buttons[INPUT_BUTTON_BACKSPACE] =
        key_down(KEY_BACKSPACE);

    state->buttons[INPUT_BUTTON_F1] =
        key_down(KEY_F1);

    state->buttons[INPUT_BUTTON_F2] =
        key_down(KEY_F2);

    state->buttons[INPUT_BUTTON_F3] =
        key_down(KEY_F3);

    state->buttons[INPUT_BUTTON_F4] =
        key_down(KEY_F4);

    state->buttons[INPUT_BUTTON_F5] =
        key_down(KEY_F5);

    state->buttons[INPUT_BUTTON_F6] =
        key_down(KEY_F6);

    state->buttons[INPUT_BUTTON_F7] =
        key_down(KEY_F7);

    state->buttons[INPUT_BUTTON_F8] =
        key_down(KEY_F8);

    state->buttons[INPUT_BUTTON_F9] =
        key_down(KEY_F9);

    state->buttons[INPUT_BUTTON_0] =
        key_down(KEY_0);

    state->buttons[INPUT_BUTTON_1] =
        key_down(KEY_1);

    state->buttons[INPUT_BUTTON_2] =
        key_down(KEY_2);

    state->buttons[INPUT_BUTTON_3] =
        key_down(KEY_3);

    state->buttons[INPUT_BUTTON_4] =
        key_down(KEY_4);

    state->buttons[INPUT_BUTTON_5] =
        key_down(KEY_5);

    state->buttons[INPUT_BUTTON_6] =
        key_down(KEY_6);

    state->buttons[INPUT_BUTTON_7] =
        key_down(KEY_7);

    state->buttons[INPUT_BUTTON_8] =
        key_down(KEY_8);

    state->buttons[INPUT_BUTTON_9] =
        key_down(KEY_9);


    /*
     * ---------------------------------------------------------
     * MOUSE
     * ---------------------------------------------------------
     */

    mouse_get_state(&mouse);

    state->mouse_x = mouse.x;
    state->mouse_y = mouse.y;
    state->mouse_present = true;

    state->buttons[INPUT_BUTTON_MOUSE_LEFT] =
        mouse.left;

    state->buttons[INPUT_BUTTON_MOUSE_MIDDLE] =
        mouse.middle;

    state->buttons[INPUT_BUTTON_MOUSE_RIGHT] =
        mouse.right;


    /*
     * ---------------------------------------------------------
     * TEXT INPUT
     * ---------------------------------------------------------
     */

    state->text_length = 0;
    state->text[0] = '\0';

    if (g_text_input_active)
    {
        bool shift =
            keyboard_is_down(KEY_SHIFT);

        uint32_t i;

        /*
         * Letters.
         */
        for (i = KEY_A; i <= KEY_Z; ++i)
        {
            KeyCode key = (KeyCode)i;
            bool down = keyboard_is_down(key);

            if (down &&
                !g_text_key_previous[key])
            {
                text_append_char(
                    state,
                    keycode_to_text(key, shift));
            }
        }

        /*
         * Numbers.
         */
        for (i = KEY_0; i <= KEY_9; ++i)
        {
            KeyCode key = (KeyCode)i;
            bool down = keyboard_is_down(key);

            if (down &&
                !g_text_key_previous[key])
            {
                text_append_char(
                    state,
                    keycode_to_text(key, shift));
            }
        }

        /*
         * Punctuation.
         */
        {
            static const KeyCode text_keys[] =
            {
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
                KEY_BACKSLASH
            };

            for (i = 0;
                 i < sizeof(text_keys) /
                     sizeof(text_keys[0]);
                 ++i)
            {
                KeyCode key = text_keys[i];
                bool down = keyboard_is_down(key);

                if (down &&
                    !g_text_key_previous[key])
                {
                    text_append_char(
                        state,
                        keycode_to_text(key, shift));
                }
            }
        }
    }

    /*
     * Update previous keyboard state after processing
     * the current frame.
     */
    {
        uint32_t i;

        for (i = 0; i < KEY_COUNT; ++i)
        {
            g_text_key_previous[i] =
                keyboard_is_down((KeyCode)i);
        }
    }


    state->quit_requested = false;
}
