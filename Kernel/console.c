
// console.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "console.h"

#include <stdbool.h>
#include <stdint.h>

#include "ACPI.h"
#include "CRT_shader.h"
#include "FAS_32.h"
#include "FAS_32_format.h"
#include "GLASS_shader.h"
#include "PCI.h"
#include "PNOConsoleCommands.h"
#include "SIMD.h"
#include "backbuffer.h"
#include "font.h"
#include "framebuffer.h"
#include "heap.h"
#include "kernel.h"
#include "keyboard.h"
#include "mouse.h"
#include "performance.h"
#include "pit.h"
#include "vga_palette.h"
#include "pool.h"
#include "renderer.h"

#include "ROM/genesis_rom.h"

#define CONSOLE_CURSOR_COLOR    66
#define CONSOLE_ACCENT_COLOR    67

// VGA DAC uses 6 bits per channel: 0 .. 63
// Keep the palette values in that range.

#define CONSOLE_BG_R            2
#define CONSOLE_BG_G            8
#define CONSOLE_BG_B            4

#define CONSOLE_TEXT_R          32
#define CONSOLE_TEXT_G          63
#define CONSOLE_TEXT_B          38

#define CONSOLE_CURSOR_R        48
#define CONSOLE_CURSOR_G        63
#define CONSOLE_CURSOR_B        50

#define CONSOLE_ACCENT_R        12
#define CONSOLE_ACCENT_G        45
#define CONSOLE_ACCENT_B        20


#define CONSOLE_CHAR_WIDTH      8   // FONT_GLYPH_SIZE 8
#define CONSOLE_CHAR_HEIGHT     8

#define CONSOLE_COLUMNS         (FB_WIDTH / CONSOLE_CHAR_WIDTH)
#define CONSOLE_ROWS            (FB_HEIGHT / CONSOLE_CHAR_HEIGHT)

#define CONSOLE_CURSOR_PERIOD   30u //  ~500 ms Cursor blink

static bool console_active = false;


// The Console is currently 40 x 30 characters at 320x240 with an 8x8 font.  One character per screen cell.
static char (*console_buffer)[CONSOLE_COLUMNS + 1] = NULL;  // +1 is the null terminator.


#define CONSOLE_FIRST_ROW 0

#define CONSOLE_ROM_DUMP_WORDS_PER_ROW  8

// Terminal output cursor.
// This is the position where console output will be written next. Typing into the command line does NOT move this cursor.
static uint32_t console_terminal_x = 0;
static uint32_t console_terminal_y = CONSOLE_FIRST_ROW;


// Current command-line state.
// console_input_start_x/y: Screen position immediately after the prompt.
// console_input_cursor: Logical character position inside console_input[].
// This is independent of the terminal output cursor.
static uint32_t console_input_start_x = 2;
static uint32_t console_input_start_y = CONSOLE_FIRST_ROW;

static uint32_t console_input_cursor = 0;

static uint32_t console_cursor_tick = 0;
static bool console_cursor_visible = true;

#define CONSOLE_GLYPH_PIXELS (CONSOLE_CHAR_WIDTH * CONSOLE_CHAR_HEIGHT)


// ☢️ Phosphor glow effect
#define CONSOLE_GLOW_STAGE_COUNT      5

#define CONSOLE_GLOW_STAGE_FRESH      0
#define CONSOLE_GLOW_STAGE_1          1
#define CONSOLE_GLOW_STAGE_2          2
#define CONSOLE_GLOW_STAGE_3          3
#define CONSOLE_GLOW_STAGE_NORMAL     4

#define CONSOLE_GLOW_FRESH_TICKS      6u
#define CONSOLE_GLOW_STAGE_1_TICKS   15u
#define CONSOLE_GLOW_STAGE_2_TICKS   30u
#define CONSOLE_GLOW_STAGE_3_TICKS   60u
#define CONSOLE_GLOW_DURATION_TICKS 120u

static uint8_t (*console_glyph_cache)[FONT_LAST_CHAR - FONT_FIRST_CHAR + 1][CONSOLE_GLYPH_PIXELS] = NULL;

// phosphor palette colors
#define CONSOLE_GLOW_FRESH_COLOR  70
#define CONSOLE_GLOW_STAGE1_COLOR 71
#define CONSOLE_GLOW_STAGE2_COLOR 72
#define CONSOLE_GLOW_STAGE3_COLOR 73

// Phosphor glow colors. The progression intentionally becomes darker and less saturated. All values are VGA DAC values: 0..63.
#define CONSOLE_GLOW_FRESH_R   52
#define CONSOLE_GLOW_FRESH_G   63
#define CONSOLE_GLOW_FRESH_B   48

#define CONSOLE_GLOW_STAGE1_R  44
#define CONSOLE_GLOW_STAGE1_G  60
#define CONSOLE_GLOW_STAGE1_B  43

#define CONSOLE_GLOW_STAGE2_R  36
#define CONSOLE_GLOW_STAGE2_G  52
#define CONSOLE_GLOW_STAGE2_B  38

#define CONSOLE_GLOW_STAGE3_R  29
#define CONSOLE_GLOW_STAGE3_G  43
#define CONSOLE_GLOW_STAGE3_B  32

// Phosphor glow state. Each cell stores the console tick at which its current character was created. Zero means that the cell currently has no active glow.
static uint32_t (*console_cell_birth)[CONSOLE_COLUMNS] = NULL;
static uint32_t console_glow_tick = 0;


// Dirty stuff
static uint8_t (*console_dirty)[CONSOLE_COLUMNS] = NULL;

static bool console_full_redraw = true;


// Command-line state
#define CONSOLE_INPUT_MAX   33    // includes NULL terminator           TODO issue with FAS (and 64-bit numbers...)
#define CONSOLE_MAX_ARGS    8

static char *console_input = NULL;

static uint32_t console_input_length = 0;

typedef void (*ConsoleCommandHandler)(int argc, char **argv);

typedef struct
{
    const char *name;
    const char *description;
    ConsoleCommandHandler handler;

} ConsoleCommand;


// History
#define CONSOLE_HISTORY_COUNT 8

static char (*console_history)[CONSOLE_INPUT_MAX] = NULL;

static uint32_t console_history_count = 0;
static int32_t console_history_cursor = -1;


// Mouse
#define CONSOLE_MOUSE_COLOR 68  // Palette entry 68

#define CONSOLE_MOUSE_R     23
#define CONSOLE_MOUSE_G     63
#define CONSOLE_MOUSE_B     47

#define CONSOLE_MOUSE_SIZE  8
// Mouse dirty rectangle
static int32_t console_previous_mouse_x = -1;
static int32_t console_previous_mouse_y = -1;

// Console Selection
static uint32_t console_selection_anchor = 0;
static bool console_selection_active = false;
static bool console_mouse_selecting = false;
static uint32_t console_mouse_selection_anchor = 0;


#define CONSOLE_SELECTION_COLOR 69

#define CONSOLE_SELECTION_R     20
#define CONSOLE_SELECTION_G     45
#define CONSOLE_SELECTION_B     63


// Prototypes
static void console_command_help(int argc, char **argv);
static void console_command_clear(int argc, char **argv);
static void console_command_reboot(int argc, char **argv);
static void console_command_shutdown(int argc, char **argv);
static void console_command_memory(int argc, char **argv);
static void console_command_echo(int argc, char **argv);
static void console_history_add(const char *input);
static void console_command_rom(int argc, char **argv);
static void console_command_status(int argc, char **argv);
static void console_command_sound(int argc, char **argv);
static void console_command_show(int argc, char **argv);
static void console_command_shader(int argc, char **argv);
static void console_command_fps(int argc, char **argv);
//BEGIN FAS Prototypes
static void console_command_fas(int argc, char **argv);
static void console_fas_print_status(FAS_Status status);
static bool console_parse_u64(const char *text, uint64_t *value);
static void console_fas_help(void);

typedef void (*ConsoleCommandHandler)(int argc, char **argv);
//END FAS Prototypes


static void console_get_input_cursor_position_at(uint32_t cursor, uint32_t *x, uint32_t *y)
{
    if (x == NULL || y == NULL) return;

    uint32_t px = console_input_start_x;
    uint32_t py = console_input_start_y;

    for (uint32_t i = 0; i < cursor; ++i)
    {
        ++px;

        if (px >= CONSOLE_COLUMNS)
        {
            px = 0;
            ++py;

            if (py >= CONSOLE_ROWS)
            {
                py = CONSOLE_ROWS - 1;
                px = CONSOLE_COLUMNS - 1;
                break;
            }
        }
    }

    *x = px;
    *y = py;
}

static void console_get_input_cursor_position(uint32_t *x, uint32_t *y)
{
    console_get_input_cursor_position_at(console_input_cursor, x, y);
}

static const ConsoleCommand console_commands[] =
{
    {
        "HELP",
        "Send help pls",
        console_command_help
    },

    {
        "CLEAR",
        "Clear the Console",
        console_command_clear
    },

    {
        "STATUS",
        "Performance counter ON/OFF",
        console_command_status
    },

    {
        "REBOOT",
        "Reboot the System",
        console_command_reboot
    },

    {
        "SHUTDOWN",
        "Shut down the System",
        console_command_shutdown
    },

    {
        "MEMORY",
        "Show the Memory Map",
        console_command_memory
    },

    {
        "ECHO",
        "Print Text",
        console_command_echo
    },

    {
        "FAS",
        "Flat-Address Storage commands",
        console_command_fas
    },

    {
        "FPS",
        "Show or set target FPS (1-1000)",
        console_command_fps
    },

    {
        "APPS",
        "List discovered PNOs",
        PNOConsoleCommand_APPS
    },
    {
        "RESCAN",
        "Refresh PNO discovery",
        PNOConsoleCommand_RESCAN
    },
    {
        "RUN",
        "Load and activate a PNO",
        PNOConsoleCommand_RUN
    },
    {
        "KILL",
        "Unload a PNO application",
        PNOConsoleCommand_KILL
    },

    {
        "ROM",
        "READ/WRITE/DUMP/RESET the ROM",
        console_command_rom
    },

    {
        "SHADER",
        "CRT/GLASS ON/OFF/TOGGLE",
        console_command_shader
    },

    {
        "SHOW",
        "Show System Information",
        console_command_show
    },

    {
        "SOUND",
        "Sound ON/OFF/TOGGLE",
        console_command_sound
    }

};

#define CONSOLE_COMMAND_COUNT (sizeof(console_commands) / sizeof(console_commands[0]))


// WARNING: Do not touch palette entries 0..63. Those belong to Clown's Mega Drive CRAM.
static void console_palette_init(void)
{
    vga_palette_set(CONSOLE_BG_COLOR, CONSOLE_BG_R, CONSOLE_BG_G, CONSOLE_BG_B);
    vga_palette_set(CONSOLE_TEXT_COLOR, CONSOLE_TEXT_R, CONSOLE_TEXT_G, CONSOLE_TEXT_B);
    vga_palette_set(CONSOLE_CURSOR_COLOR, CONSOLE_CURSOR_R, CONSOLE_CURSOR_G, CONSOLE_CURSOR_B);
    vga_palette_set(CONSOLE_ACCENT_COLOR, CONSOLE_ACCENT_R, CONSOLE_ACCENT_G, CONSOLE_ACCENT_B);
    vga_palette_set(CONSOLE_MOUSE_COLOR, CONSOLE_MOUSE_R, CONSOLE_MOUSE_G, CONSOLE_MOUSE_B);
    vga_palette_set(CONSOLE_SELECTION_COLOR, CONSOLE_SELECTION_R, CONSOLE_SELECTION_G, CONSOLE_SELECTION_B);
    vga_palette_set(CONSOLE_GLOW_FRESH_COLOR, CONSOLE_GLOW_FRESH_R, CONSOLE_GLOW_FRESH_G, CONSOLE_GLOW_FRESH_B);
    vga_palette_set(CONSOLE_GLOW_STAGE1_COLOR, CONSOLE_GLOW_STAGE1_R, CONSOLE_GLOW_STAGE1_G, CONSOLE_GLOW_STAGE1_B);
    vga_palette_set(CONSOLE_GLOW_STAGE2_COLOR, CONSOLE_GLOW_STAGE2_R, CONSOLE_GLOW_STAGE2_G, CONSOLE_GLOW_STAGE2_B);
    vga_palette_set(CONSOLE_GLOW_STAGE3_COLOR, CONSOLE_GLOW_STAGE3_R, CONSOLE_GLOW_STAGE3_G, CONSOLE_GLOW_STAGE3_B);
}

static void console_mark_dirty(uint32_t x, uint32_t y)
{
    if (x >= CONSOLE_COLUMNS)   return;
    if (y >= CONSOLE_ROWS)      return;

    console_dirty[y][x] = 1;
}

static void console_mark_all_dirty(void)
{
    for (uint32_t y = 0; y < CONSOLE_ROWS; ++y)
    {
        for (uint32_t x = 0; x < CONSOLE_COLUMNS; ++x)
        {
            console_dirty[y][x] = 1;
        }
    }
}

static void console_mark_input_cursor_dirty(void)
{
    uint32_t x;
    uint32_t y;

    console_get_input_cursor_position(&x, &y);
    console_mark_dirty(x, y);
}



static uint32_t console_selection_start(void)
{
    if (console_selection_anchor < console_input_cursor)
        return console_selection_anchor;

    return console_input_cursor;
}

static uint32_t console_selection_end(void)
{
    if (console_selection_anchor > console_input_cursor)
        return console_selection_anchor;

    return console_input_cursor;
}

static bool console_has_selection(void)
{
    return console_selection_active && console_selection_anchor != console_input_cursor;
}

static bool console_input_index_selected(uint32_t index)
{
    if (!console_has_selection())   return false;

    return index >= console_selection_start() && index < console_selection_end();
}

static void console_selection_clear(void)
{
    if (!console_has_selection())
    {
        console_selection_active = false;
        return;
    }

    uint32_t start = console_selection_start();
    uint32_t end = console_selection_end();

    console_selection_active = false;

    // " <= end" represents the caret position; redraw the cell where the caret may appear.
    for (uint32_t i = start; i <= end; ++i)
    {
        uint32_t x;
        uint32_t y;

        console_get_input_cursor_position_at(i, &x, &y);
        console_mark_dirty(x, y);
    }
}

static void console_selection_begin_if_needed(void)
{
    if (!console_selection_active)
    {
        console_selection_anchor = console_input_cursor;
        console_selection_active = true;
    }
}

static void console_mark_input_area_dirty(void)
{
    uint32_t x = console_input_start_x;
    uint32_t y = console_input_start_y;

    for (uint32_t i = 0; i < CONSOLE_INPUT_MAX - 1; ++i)
    {
        console_mark_dirty(x, y);

        ++x;

        if (x >= CONSOLE_COLUMNS)
        {
            x = 0;
            ++y;

            if (y >= CONSOLE_ROWS)
                break;
        }
    }
}

static void console_move_input_cursor_selecting(uint32_t new_cursor, bool selecting)
{
    if (new_cursor > console_input_length)
        new_cursor = console_input_length;

    if (selecting)
    {
        console_selection_begin_if_needed();
    }
    else
    {
        if (console_has_selection())
        {
            // Normal movement collapses the selection in the direction implied by the cursor.
            uint32_t start = console_selection_start();
            uint32_t end = console_selection_end();

            if (new_cursor == console_input_cursor)
            {
                console_selection_clear();  return;
            }

            if (console_input_cursor == start)      new_cursor = start;
            else if (console_input_cursor == end)   new_cursor = end;

            console_selection_clear();
        }

        console_selection_active = false;
    }

    console_input_cursor = new_cursor;

    // The selection state may have changed over an arbitrary range.
    // Repaint the complete editable input area.
    console_mark_input_area_dirty();

}

static void console_input_move_left(bool shift)
{
    if (!shift && console_has_selection())
    {
        console_move_input_cursor_selecting(console_selection_start(), false);
        return;
    }

    if (console_input_cursor == 0)  return;

    console_move_input_cursor_selecting(console_input_cursor - 1, shift);
}

static void console_input_move_right(bool shift)
{
    if (!shift && console_has_selection())
    {
        console_move_input_cursor_selecting(console_selection_end(), false);
        return;
    }

    if (console_input_cursor >= console_input_length)   return;

    console_move_input_cursor_selecting(console_input_cursor + 1, shift);
}

static void console_input_move_home(bool shift)
{
    console_move_input_cursor_selecting(0, shift);
}

static void console_input_move_end(bool shift)
{
    console_move_input_cursor_selecting(console_input_length, shift);
}

static bool console_get_input_position_from_mouse(uint32_t mouse_x, uint32_t mouse_y, uint32_t *position)
{
    if (position == NULL)   return false;

    uint32_t cell_x = mouse_x / CONSOLE_CHAR_WIDTH;
    uint32_t cell_y = mouse_y / CONSOLE_CHAR_HEIGHT;

    if (cell_x >= CONSOLE_COLUMNS || cell_y >= CONSOLE_ROWS)
    {
        return false;
    }

    uint32_t cursor = 0;

    uint32_t x = console_input_start_x;
    uint32_t y = console_input_start_y;

    while (cursor < console_input_length)
    {
        if (x == cell_x && y == cell_y)
        {
            if ((mouse_x % CONSOLE_CHAR_WIDTH) >= CONSOLE_CHAR_WIDTH / 2)
            {
                ++cursor;
            }

            *position = cursor;
            return true;
        }

        ++cursor;
        ++x;

        if (x >= CONSOLE_COLUMNS)
        {
            x = 0;
            ++y;
        }

        if (y >= CONSOLE_ROWS)
            break;
    }

    // Clicking immediately after the input places the cursor at the end.
    if (cell_x == x && cell_y == y)
    {
        *position = console_input_length;
        return true;
    }

    return false;
}

static void console_mouse_selection_begin(void)
{
    uint32_t position;

    if (!console_get_input_position_from_mouse((uint32_t)mouse_get_x(), (uint32_t)mouse_get_y(), &position))
    {
        return;
    }

    console_mouse_selecting = true;
    console_mouse_selection_anchor = position;

    console_selection_anchor = position;
    console_input_cursor = position;

    // A click by itself is only a caret move. Selection becomes active once the mouse moves.
    console_selection_active = false;

    console_mark_all_dirty();
}

static void console_mouse_selection_update(void)
{
    if (!console_mouse_selecting)   return;

    uint32_t position;

    if (!console_get_input_position_from_mouse((uint32_t)mouse_get_x(), (uint32_t)mouse_get_y(), &position))
    {
        return;
    }

    if (position == console_input_cursor)   return;

    console_input_cursor = position;
    console_selection_anchor = console_mouse_selection_anchor;

    console_selection_active = console_selection_anchor != console_input_cursor;

    console_mark_all_dirty();
}


static void console_mouse_selection_end(void)
{
    console_mouse_selecting = false;

    if (console_selection_anchor == console_input_cursor)
        console_selection_active = false;
}

static bool console_get_input_index_at_cell(uint32_t cell_x, uint32_t cell_y, uint32_t *index)
{
    if (index == NULL) return false;

    uint32_t x = console_input_start_x;
    uint32_t y = console_input_start_y;

    for (uint32_t i = 0; i < console_input_length; ++i)
    {
        if (x == cell_x && y == cell_y)
        {
            *index = i;
            return true;
        }

        ++x;

        if (x >= CONSOLE_COLUMNS)
        {
            x = 0;
            ++y;
        }

        if (y >= CONSOLE_ROWS)
            return false;
    }

    return false;
}

void console_request_full_redraw(void)
{
    console_full_redraw = true;
    console_mark_all_dirty();
}

static uint8_t console_get_glow_stage(uint32_t x, uint32_t y)
{
    if (x >= CONSOLE_COLUMNS)
        return CONSOLE_GLOW_STAGE_NORMAL;

    if (y >= CONSOLE_ROWS)
        return CONSOLE_GLOW_STAGE_NORMAL;

    uint32_t birth = console_cell_birth[y][x];

    if (birth == 0)
        return CONSOLE_GLOW_STAGE_NORMAL;

    uint32_t age = console_glow_tick - birth;

    if (age < CONSOLE_GLOW_FRESH_TICKS)
        return CONSOLE_GLOW_STAGE_FRESH;

    if (age < CONSOLE_GLOW_STAGE_1_TICKS)
        return CONSOLE_GLOW_STAGE_1;

    if (age < CONSOLE_GLOW_STAGE_2_TICKS)
        return CONSOLE_GLOW_STAGE_2;

    if (age < CONSOLE_GLOW_STAGE_3_TICKS)
        return CONSOLE_GLOW_STAGE_3;

    return CONSOLE_GLOW_STAGE_NORMAL;
}

static void console_put_char(
    uint32_t x,
    uint32_t y,
    char c
)
{
    if (x >= CONSOLE_COLUMNS)
        return;

    if (y >= CONSOLE_ROWS)
        return;

    if (console_buffer[y][x] == c)
        return;

    console_buffer[y][x] = c;

    // Spaces are background, so they should not create a phosphor flash when text is erased.
    if (c == ' ')
    {
        console_cell_birth[y][x] = 0;
    }
    else
    {
        // Current tick + 1 avoids using zero as a valid birth timestamp.
        console_cell_birth[y][x] = console_glow_tick + 1;
    }

    console_mark_dirty(x, y);
}

static void console_clear_row(uint32_t y)
{
    if (y >= CONSOLE_ROWS)
        return;

    for (uint32_t x = 0;
         x < CONSOLE_COLUMNS;
         ++x)
    {
        console_buffer[y][x] = ' ';
        console_cell_birth[y][x] = 0;
        console_dirty[y][x] = 1;
    }

    console_buffer[y][CONSOLE_COLUMNS] = '\0';
}

static void console_clear_buffer(void)
{
    for (uint32_t y = 0;
         y < CONSOLE_ROWS;
         ++y)
    {
        console_clear_row(y);
    }
}

static void console_scroll(void)
{
    for (uint32_t y = CONSOLE_FIRST_ROW + 1; y < CONSOLE_ROWS; ++y)
    {
        for (uint32_t x = 0; x < CONSOLE_COLUMNS; ++x)
        {
            console_buffer[y - 1][x] = console_buffer[y][x];

            console_cell_birth[y - 1][x] = console_cell_birth[y][x];

            console_dirty[y - 1][x] = 1;
        }

        console_buffer[y - 1][CONSOLE_COLUMNS] = '\0';
    }

    console_clear_row(CONSOLE_ROWS - 1);

    console_terminal_x = 0;
    console_terminal_y = CONSOLE_ROWS - 1;
}

static void console_mark_current_input_cursor_dirty(void)
{
    uint32_t x;
    uint32_t y;

    console_get_input_cursor_position(&x, &y);
    console_mark_dirty(x, y);
}


static void console_redraw_input_line(void)
{
    uint32_t x = console_input_start_x;
    uint32_t y = console_input_start_y;

    for (uint32_t i = 0; i < CONSOLE_INPUT_MAX - 1; ++i)
    {
        char desired = ' ';

        if (i < console_input_length)
            desired = console_input[i];

        console_put_char(x, y, desired);

        ++x;

        if (x >= CONSOLE_COLUMNS)
        {
            x = 0;
            ++y;

            if (y >= CONSOLE_ROWS)
                break;
        }
    }

    console_mark_input_area_dirty();
    console_mark_current_input_cursor_dirty();
}

static bool console_delete_selection(void)
{
    if (!console_has_selection())   return false;

    uint32_t start = console_selection_start();
    uint32_t end = console_selection_end();
    uint32_t count = end - start;

    for (uint32_t i = start; i + count < console_input_length; ++i)
    {
        console_input[i] = console_input[i + count];
    }

    console_input_length -= count;
    console_input[console_input_length] = '\0';

    console_input_cursor = start;
    console_selection_anchor = start;
    console_selection_active = false;

    console_history_cursor = -1;

    console_redraw_input_line();

    return true;
}

static void console_input_insert_char(char c)
{
    if (console_has_selection())    console_delete_selection();

    if (console_input_length + 1 >= CONSOLE_INPUT_MAX)  return;

    // The old cursor will disappear after the edit.
    console_mark_current_input_cursor_dirty();

    for (uint32_t i = console_input_length; i > console_input_cursor; --i)
    {
        console_input[i] = console_input[i - 1];
    }

    console_input[console_input_cursor] = c;

    ++console_input_length;
    ++console_input_cursor;

    console_input[console_input_length] = '\0';

    console_history_cursor = -1;

    console_redraw_input_line();
}

static void console_input_backspace(void)
{

    if (console_delete_selection()) return;

    if (console_input_cursor == 0)  return;

    // The cursor is currently here. Its old framebuffer pixels must be removed.
    console_mark_current_input_cursor_dirty();

    for (uint32_t i = console_input_cursor - 1; i < console_input_length - 1; ++i)
    {
        console_input[i] = console_input[i + 1];
    }

    --console_input_length;
    --console_input_cursor;

    console_input[console_input_length] = '\0';

    console_history_cursor = -1;

    // This marks the new cursor and redraws the line.
    console_redraw_input_line();
}

static void console_begin_input_line(void)
{
    console_put_char(console_terminal_x, console_terminal_y, '>');

    ++console_terminal_x;

    console_put_char(console_terminal_x, console_terminal_y, ' ');

    ++console_terminal_x;

    console_input_start_x = console_terminal_x;
    console_input_start_y = console_terminal_y;

    console_input_cursor = 0;

    // Start every new command with a visible cursor.
    console_cursor_tick = 0;
    console_cursor_visible = true;

    console_mark_input_cursor_dirty();
}

static void console_output_newline(void)
{
    if (console_terminal_y + 1 >= CONSOLE_ROWS)
    {
        console_scroll();

        console_terminal_x = 0;
        console_terminal_y = CONSOLE_ROWS - 1;

        return;
    }

    console_terminal_x = 0;
    ++console_terminal_y;
}

static void console_newline(void)
{
    console_output_newline();
}

static void console_output_append_char(char c)
{
    if (console_terminal_x >= CONSOLE_COLUMNS)
        console_output_newline();

    console_put_char(console_terminal_x, console_terminal_y, c);

    ++console_terminal_x;

    if (console_terminal_x >= CONSOLE_COLUMNS)  console_output_newline();
}

void console_putchar(char c)
{
    if (c == '\n')
    {
        console_output_newline();
        return;
    }

    console_output_append_char(c);
}

static void console_new_prompt(void)
{
    console_output_newline();
    console_begin_input_line();
}

static void console_write(const char *text)
{
    if (text == NULL)   return;

    while (*text)
    {
        console_putchar(*text++);
    }
}

static void console_write_hex(uint32_t value)
{
    static const char hex[] = "0123456789ABCDEF";

    console_write("0x");

    for (int32_t shift = 28; shift >= 0; shift -= 4)
    {
        console_putchar(hex[(value >> shift) & 0xF]);
    }
}

void console_write_line(const char *text)
{
    console_write(text);
    console_putchar('\n');
}

static void console_command_reboot(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    reboot();
}

static void console_command_shutdown(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    shutdown();
}

static char console_ascii_lower(char c)
{
    if (c >= 'A' && c <= 'Z')   return (char)(c - 'A' + 'a');

    return c;
}

static bool console_string_equal(const char *a, const char *b)
{
    if (a == NULL || b == NULL) return false;

    while (*a && *b)
    {
        if (console_ascii_lower(*a) != console_ascii_lower(*b)) return false;

        ++a;
        ++b;
    }

    return *a == '\0' && *b == '\0';
}

//BEGIN memory
static void console_write_hex_compact(uint32_t value)
{
    static const char hex[] = "0123456789ABCDEF";

    for (int32_t shift = 28; shift >= 0; shift -= 4)
        console_putchar(hex[(value >> shift) & 0xF]);
}

static void console_write_uint(uint32_t value)
{
    char buffer[10];
    uint32_t i = 0;

    do
    {
        buffer[i++] = (char)('0' + value % 10u);
        value /= 10u;
    }
    while (value != 0);

    while (i != 0)
        console_putchar(buffer[--i]);
}

static void console_write_size(uint32_t bytes)
{
    uint32_t unit;
    uint32_t tenths;
    const char *suffix;

    if (bytes >= 1024u * 1024u)
    {
        unit = 1024u * 1024u;
        suffix = "MiB";
    }
    else if (bytes >= 1024u)
    {
        unit = 1024u;
        suffix = "KiB";
    }
    else
    {
        console_write_uint(bytes);
        console_write("B");
        return;
    }

    tenths = (bytes * 10u + unit / 2u) / unit;

    console_write_uint(tenths / 10u);

    if (tenths % 10u)
    {
        console_putchar('.');
        console_write_uint(tenths % 10u);
    }

    console_write(suffix);
}

static void console_write_region(const char *name, uintptr_t base, uint32_t size)
{
    console_write("  ");
    console_write(name);
    console_write(" ");

    console_write_hex_compact((uint32_t)base);
    console_putchar('-');
    console_write_hex_compact((uint32_t)(base + size));

    console_putchar(' ');
    console_write_size(size);
    console_putchar('\n');
}

static void console_memory_pool_stats(void)
{
    PoolStats stats;

    if (!pool_get_stats(&stats))
    {
        console_write_line("    STATS UNAVAILABLE");
        return;
    }

    console_write("   USED: ");
    console_write_size((uint32_t)stats.allocated_bytes);

    console_write("    FREE: ");
    console_write_size((uint32_t)stats.free_bytes);

    console_putchar('\n');
}

static void console_write_kernel_region(void)
{
    uintptr_t start = RAM_KERNEL_LOAD;
    uintptr_t end = (uintptr_t)&kernel_end;

    if (end <= start)
    {
        console_write_line("  KERNEL INVALID");
        return;
    }

    console_write("  KERNEL ");

    console_write_hex_compact((uint32_t)start);
    console_putchar('-');
    console_write_hex_compact((uint32_t)end);

    console_putchar(' ');
    console_write_size((uint32_t)(end - start));
    console_putchar('\n');
}



static void console_write_hex64_compact(uint64_t value)
{
    static const char hex[] = "0123456789ABCDEF";

    for (int32_t shift = 60; shift >= 0; shift -= 4)
        console_putchar(hex[(value >> shift) & 0xF]);
}

static void console_write_size64(uint64_t bytes)
{
    uint64_t unit;
    uint64_t tenths;
    const char *suffix;

    if (bytes >= 1024ULL * 1024ULL)
    {
        unit = 1024ULL * 1024ULL;
        suffix = "MiB";
    }
    else if (bytes >= 1024ULL)
    {
        unit = 1024ULL;
        suffix = "KiB";
    }
    else
    {
        console_write_uint((uint32_t)bytes);
        console_write("B");
        return;
    }

    tenths = bytes / unit * 10ULL +
    ((bytes % unit) * 10ULL + unit / 2ULL) / unit;

    console_write_uint((uint32_t)(tenths / 10ULL));

    if (tenths % 10ULL)
    {
        console_putchar('.');
        console_write_uint((uint32_t)(tenths % 10ULL));
    }

    console_write(suffix);
}

extern uint32_t boot_info_ptr;

static void console_memory_video(void)
{
    const BOOT_INFO *BootInfo;

    if (boot_info_ptr == 0)
    {
        console_write_line("  MODE-X 320x240 8bpp 4P");
        return;
    }

    BootInfo = (const BOOT_INFO *)(uintptr_t)boot_info_ptr;

    if (BootInfo->version != BOOT_INFO_VERSION ||
        BootInfo->size < sizeof(BOOT_INFO))
    {
        console_write_line("  VIDEO INFO INVALID");
        return;
    }

    if (BootInfo->boot_source == BOOT_SOURCE_BIOS)
    {
        console_write_line("  MODE-X 320x240 8bpp 4P");
        return;
    }

    if (BootInfo->boot_source != BOOT_SOURCE_UEFI)
    {
        console_write_line("  UNKNOWN BACKEND");
        return;
    }

    if (!(BootInfo->flags & BOOT_FLAG_GOP_AVAILABLE))
    {
        console_write_line("  GOP UNAVAILABLE");
        return;
    }

    if (BootInfo->framebuffer_format == GOP_PIXEL_BLT_ONLY)
    {
        console_write_line("  GOP BLT ONLY");
        return;
    }

    if (BootInfo->framebuffer_address == 0 ||
        BootInfo->framebuffer_size == 0)
    {
        console_write_line("  GOP FRAMEBUFFER INVALID");
        return;
    }

    console_write("  GOP    ");
    console_write_uint(BootInfo->framebuffer_width);
    console_putchar('x');
    console_write_uint(BootInfo->framebuffer_height);
    console_putchar('\n');

    console_write("  FRAMEB. ");

    console_write_hex64_compact(BootInfo->framebuffer_address);

    console_putchar(' ');

    console_write_size64(BootInfo->framebuffer_size);

    console_putchar('\n');
}

static void console_memory_heap_stats(void)
{
    HeapStats stats;

    if (!kmem_get_stats(&stats))
    {
        console_write_line("   STATS UNAVAILABLE");
        return;
    }

    console_write("   USED: ");
    console_write_size((uint32_t)stats.allocated_bytes);

    console_write("      FREE: ");
    console_write_size((uint32_t)stats.free_bytes);

    console_putchar('\n');
}

static void console_memory_all(void)
{
    console_write_line("BOOT");

    console_write_kernel_region();
    console_write_region("STACK ", RAM_STACK_BOTTOM, RAM_STACK_SIZE);

    console_write_line("RAM");

    console_write_region("HEAP  ", RAM_HEAP_START, RAM_HEAP_SIZE);
    console_memory_heap_stats();

    console_write_region("POOL  ", RAM_POOL_BASE, RAM_POOL_SIZE);
    console_memory_pool_stats();
    console_write_region("DMA   ", RAM_DMA_BASE, RAM_DMA_SIZE);

    console_write_line("DATA  ");

    console_write_region("ROM   ", RAM_ROM_BASE, RAM_ROM_MAX_SIZE);
    console_write_region("BACKUP", RAM_ROM_BACKUP_BASE, RAM_ROM_BACKUP_SIZE);
    console_write_region("AUDIO ", RAM_AUDIO_BASE, AUDIO_BLOB_SIZE);

    console_write_line("VIDEO");
    console_memory_video();
}

static void console_command_memory(int argc, char **argv)
{
    if (argc == 1)
    {
        console_memory_all();
        return;
    }

    if (argc != 2)
    {
        console_write_line("MEMORY [HEAP|POOL|ROM|BACKUP|DMA|STACK|AUDIO|KERNEL|VIDEO]");
        return;
    }

    if (console_string_equal(argv[1], "HEAP"))
    {
        console_write_region("HEAP", RAM_HEAP_START, RAM_HEAP_SIZE);
        console_memory_heap_stats();
    }

    else if (console_string_equal(argv[1], "POOL"))
    {
        console_write_region("POOL", RAM_POOL_BASE, RAM_POOL_SIZE);
        console_memory_pool_stats();
    }

    else if (console_string_equal(argv[1], "ROM"))
        console_write_region("ROM", RAM_ROM_BASE, RAM_ROM_MAX_SIZE);

    else if (console_string_equal(argv[1], "BACKUP"))
        console_write_region("BACKUP", RAM_ROM_BACKUP_BASE, RAM_ROM_BACKUP_SIZE);

    else if (console_string_equal(argv[1], "DMA"))
        console_write_region("DMA", RAM_DMA_BASE, RAM_DMA_SIZE);

    else if (console_string_equal(argv[1], "STACK"))
        console_write_region("STACK", RAM_STACK_BOTTOM, RAM_STACK_SIZE);

    else if (console_string_equal(argv[1], "AUDIO"))
        console_write_region("AUDIO", RAM_AUDIO_BASE, AUDIO_BLOB_SIZE);

    else if (console_string_equal(argv[1], "KERNEL"))
        console_write_kernel_region();

    else if (console_string_equal(argv[1], "VIDEO"))
        console_memory_video();

    else
        console_write_line("Unknown memory region.");
}
//END memory

static void console_command_help(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    console_write_line("Available Commands:");

    for (uint32_t i = 0; i < CONSOLE_COMMAND_COUNT; ++i)
    {
        console_write("  ");
        console_write(console_commands[i].name);
        console_write(" - ");
        console_write_line(console_commands[i].description);
    }
}

static const ConsoleCommand *console_find_command(const char *name)
{
    for (uint32_t i = 0; i < CONSOLE_COMMAND_COUNT; ++i)
         {
             if (console_string_equal(name, console_commands[i].name))
             {
                 return &console_commands[i];
             }
         }

         return NULL;
}

static int console_tokenize(char *input, char **argv, int max_args)
{
    int argc = 0;

    while (*input && argc < max_args)
    {
        // Skip spaces.
        while (*input == ' ')   ++input;

        if (*input == '\0') break;

        argv[argc++] = input;

        // Find end of argument.
        while (*input && *input != ' ') ++input;

        if (*input == '\0')
            break;

        *input++ = '\0';
    }

    return argc;
}

static void console_reset_input(void)
{
    console_input_length = 0;
    console_input_cursor = 0;
    console_input[0] = '\0';

    console_selection_anchor = 0;
    console_selection_active = false;
    console_mouse_selecting = false;
    console_mouse_selection_anchor = 0;

    console_history_cursor = -1;
}

static void console_command_clear(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    console_clear_buffer();

    console_terminal_x = 0;
    console_terminal_y = CONSOLE_FIRST_ROW;

    console_reset_input();

    console_begin_input_line();

    console_request_full_redraw();
}

static void console_command_echo(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i)
    {
        if (i > 1)
            console_putchar(' ');

        console_write(argv[i]);
    }

    console_putchar('\n');
}

static void console_commit_input(void)  // NOTE: bridge between: TERMINAL OUTPUT & EDITABLE INPUT
{
    uint32_t x;
    uint32_t y;

    console_get_input_cursor_position_at(console_input_length, &x, &y);

    console_terminal_x = x;
    console_terminal_y = y;
}

static bool console_parse_hex_u32(const char *text, uint32_t *value)
{
    if (text == NULL || value == NULL)  return false;

    uint32_t result = 0;
    bool have_digit = false;

    if (text[0] == '0' && (text[1] == 'X' || text[1] == 'x'))
    {
        text += 2;
    }

    while (*text)
    {
        char c = *text++;

        uint32_t digit;

        if      (c >= '0' && c <= '9')  digit = (uint32_t)(c - '0');
        else if (c >= 'A' && c <= 'F')  digit = (uint32_t)(c - 'A' + 10);
        else if (c >= 'a' && c <= 'f')  digit = (uint32_t)(c - 'a' + 10);
        else
            return false;

        if (result > 0x0FFFFFFFu)   return false; // rejects the next digit whenever it would overflow.

        result = (result << 4) | digit;
        have_digit = true;
    }

    if (!have_digit)    return false;

    *value = result;

    return true;
}

static void console_write_hex_fixed(uint32_t value, uint32_t digits)
{
    static const char hex[] = "0123456789ABCDEF";

    if (digits == 0)    return;

    if (digits > 8) digits = 8;

    for (int32_t shift = (int32_t)(digits * 4) - 4; shift >= 0; shift -= 4)
    {
        console_putchar(hex[(value >> shift) & 0xF]);
    }
}

//BEGIN ROM
static void console_write_rom_word(uint32_t address)
{
    uint16_t value;

    if (!clown_rom_read_word(address, &value))
    {
        console_write("???? ");
        return;
    }

    console_write_hex_fixed(value, 4);
    console_putchar(' ');
}

static void console_write_rom_dump_row(uint32_t address, uint32_t word_count)
{
    console_write_hex(address);
    console_write(": ");
    console_putchar('\n');

    for (uint32_t i = 0; i < CONSOLE_ROM_DUMP_WORDS_PER_ROW; ++i)
    {
        if (i >= word_count)
        {
            console_write("       ");
            continue;
        }

        console_write_rom_word(address + i * 2);
    }

    console_putchar('\n');
}

static void console_command_rom_dump(uint32_t address, uint32_t word_count)
{
    for (uint32_t row = 0; row < word_count; row += CONSOLE_ROM_DUMP_WORDS_PER_ROW)
    {
        uint32_t row_address = address + row * 2;
        uint32_t row_words = word_count - row;

        if (row_words > CONSOLE_ROM_DUMP_WORDS_PER_ROW) row_words = CONSOLE_ROM_DUMP_WORDS_PER_ROW;

        console_write_rom_dump_row(row_address, row_words);
    }
}

static void console_command_rom(int argc, char **argv)
{
    if (argc == 1)
    {
        console_write_line("Rom Commands:");
        console_write_line("  ROM READ <Address>");
        console_write_line("  ROM WRITE <Address> <Word>");
        console_write_line("  ROM DUMP <Address> <Words>");
        console_write_line("  ROM RESET");
        return;
    }

    if (console_string_equal(argv[1], "READ"))
    {
        uint32_t address;
        uint16_t value;

        if (argc != 3 ||
            !console_parse_hex_u32(argv[2], &address) || !clown_rom_read_word(address, &value))

        {
            console_write_line("Usage: ROM READ <Address>");
            return;
        }

        console_write("ROM[");
        console_write_hex(address);
        console_write("] = ");
        console_write_hex(value & 0xFFFFu);
        console_putchar('\n');

        return;
    }

    if (console_string_equal(argv[1], "WRITE"))
    {
        uint32_t address;
        uint32_t value;

        if (argc != 4 || !console_parse_hex_u32(argv[2], &address) || !console_parse_hex_u32(argv[3], &value) || value > 0xFFFFu)
        {
            console_write_line("Usage: ROM WRITE <Address> <Word>");
            return;
        }

        uint16_t old_value;

        if (!clown_rom_read_word(address, &old_value))
        {
            console_write_line("ROM READ failed");
            return;
        }

        if (!clown_rom_write_word(address, (uint16_t)value))
        {
            console_write_line("ROM WRITE failed");
            return;
        }

        console_putchar('\n');
        console_write("ROM[");
        console_write_hex(address);
        console_write("]: ");
        console_write_hex(old_value);
        console_putchar('\n');
        console_write("ROM overwritten  ");
        console_write_hex((uint16_t)value);
        console_putchar('\n');

        return;
    }

    if (console_string_equal(argv[1], "RESET"))
    {
        if (argc != 2)
        {
            console_write_line(
                "Usage: ROM RESET");
            return;
        }

        if (!clown_rom_reset())
        {
            console_write_line("ROM RESET failed");
            return;
        }

        console_write_line("ROM restored");
        return;
    }

    if (console_string_equal(argv[1], "DUMP"))
    {
        uint32_t address;
        uint32_t word_count;

        if (argc != 4 || !console_parse_hex_u32(argv[2], &address) || !console_parse_hex_u32(argv[3], &word_count) || word_count == 0)
        {
            console_write_line("Usage: ROM DUMP <Address> <Word>");
            return;
        }

        if (!clown_rom_address_valid(address))
        {
            console_write_line("ROM Address invalid");
            return;
        }

        if (word_count > 256)
        {
            console_write_line("ROM DUMP too large");
            return;
        }

        console_command_rom_dump(address, word_count);

        return;
    }

    console_write_line("Unknown ROM Command");
}
//END ROM

static void console_command_status(int argc, char **argv)
{
    if (argc == 1)
    {
        console_write("Performance counter: ");

        if (performance_is_enabled())
            console_write_line("ON");
        else
            console_write_line("OFF");

        console_write_line("Usage: STATUS [ON|OFF|TOGGLE]");

        return;
    }

    if (argc != 2)
    {
        console_write_line("Usage: STATUS [ON|OFF|TOGGLE]");
        return;
    }

    if (console_string_equal(argv[1], "ON"))
    {
        performance_set_enabled(true);

        console_write_line("Performance counter: ON");

        // HUD occupies console cells, so make the console redraw them.
        console_request_full_redraw();

        return;
    }

    if (console_string_equal(argv[1], "OFF"))
    {
        performance_set_enabled(false);

        console_write_line("Performance counter: OFF");

        // Remove old HUD pixels / redraw console underneath.
        console_request_full_redraw();

        return;
    }

    if (console_string_equal(argv[1], "TOGGLE"))
    {
        performance_toggle();

        if (performance_is_enabled())
            console_write_line("Performance counter: ON");
        else
            console_write_line("Performance counter: OFF");

        console_request_full_redraw();

        return;
    }

    console_write_line("Usage: STATUS [ON|OFF|TOGGLE]");
}

//BEGIN PCI // TODO
static void console_command_show_pci_device(uint32_t index, const PCI_DEVICE *device)
{
    console_putchar('\n');
    console_write("PCI [");
    console_write_hex_fixed(index, 2);
    console_write("] ");
    console_write_line(pci_get_class_name(device->class_code));

    console_write("    BDF:        ");
    console_write_hex_fixed(device->bus, 2);
    console_putchar(':');
    console_write_hex_fixed(device->device, 2);
    console_putchar('.');
    console_write_hex_fixed(device->function, 1);
    console_putchar('\n');

    console_write("    Vendor ID:  ");
    console_write_hex_fixed(device->vendor_id, 4);
    console_putchar('\n');

    console_write("    Device ID:  ");
    console_write_hex_fixed(device->device_id, 4);
    console_putchar('\n');

    console_write("    Command:    ");
    console_write_hex_fixed(device->command, 4);
    console_putchar('\n');

    console_write("    Status:     ");
    console_write_hex_fixed(device->status, 4);
    console_putchar('\n');

    console_write("    Class:      ");
    console_write_hex_fixed(device->class_code, 2);
    console_putchar('\n');

    console_write("    Subclass:   ");
    console_write_hex_fixed(device->subclass, 2);

    console_write("  Prog IF: ");
    console_write_hex_fixed(device->prog_if, 2);

    console_putchar('\n');

    console_write("    Revision:   ");
    console_write_hex_fixed(device->revision_id, 2);
    console_putchar('\n');

    console_write("    Header:     ");
    console_write_hex_fixed((uint32_t)(device->header_type & 0x7Fu), 2);
    console_putchar('\n');

    console_write("    IRQ:        ");
    console_write_hex_fixed(device->interrupt_line, 2);

    console_write("  PIN: ");
    console_write_hex_fixed(device->interrupt_pin, 2);

    console_putchar('\n');

    for (uint32_t i = 0; i < PCI_BAR_COUNT; ++i)
    {
        const PCI_BAR *bar = &device->bars[i];

        if (!bar->present)  continue;

        console_write("    BAR");
        console_write_hex_fixed(i, 1);
        console_write(": ");

        if (bar->is_io)
        {
            console_write("I/O BASE=");
            console_write_hex_fixed((uint32_t)bar->base, 8);

            console_putchar('\n');
            console_write("          SIZE=");
            console_write_hex_fixed((uint32_t)bar->size, 8);
        }
        else if (bar->is_64bit)
        {
            console_write("MMIO64 BASE=");
            console_write_hex_fixed((uint32_t)(bar->base>> 32), 8);
            console_write_hex_fixed((uint32_t)bar->base, 8);

            console_putchar('\n');
            console_write("          SIZE=");
            console_write_hex_fixed((uint32_t)(bar->size>> 32), 8);
            console_write_hex_fixed((uint32_t)bar->size, 8);
        }
        else
        {
            console_write("MMIO32 BASE=");
            console_write_hex_fixed((uint32_t)bar->base, 8);

            console_putchar('\n');
            console_write("          SIZE=");
            console_write_hex_fixed((uint32_t)bar->size, 8);
        }

        if (!bar->is_io)
        {
            if (bar->prefetchable)
                console_write(" PREFETCH");
            else
                console_write(" NONPREFETCH");
        }

        console_putchar('\n');
    }
}

static void console_command_show_pci(int argc, char **argv)
{
    uint32_t index;

    if (argc == 2)
    {
        for (index = 0; index < pci_get_device_count(); ++index)
        {
            const PCI_DEVICE *device = pci_get_device(index);

            console_write("[");
            console_write_hex_fixed(index, 2);
            console_write("] ");

            console_write_hex_fixed(device->bus, 2);
            console_putchar(':');
            console_write_hex_fixed(device->device, 2);
            console_putchar('.');
            console_write_hex_fixed(device->function, 1);

            console_write(" VID=");
            console_write_hex_fixed(device->vendor_id, 4);

            console_write(" DID=");
            console_write_hex_fixed(device->device_id, 4);

            console_write(" ");
            console_write_line(pci_get_class_name(device->class_code));
        }
        return;
    }

    if (argc == 3)
    {
        if (!console_parse_hex_u32(argv[2], &index))
        {
            console_write_line("Usage: SHOW PCI [N]");
            return;
        }

        if (index >= pci_get_device_count())
        {
            console_write_line("PCI device index out of range");
            return;
        }

        console_command_show_pci_device(index, pci_get_device(index));
        return;
    }

    console_write_line("Usage: SHOW PCI [N]");
}

static void console_command_shader(int argc, char **argv)
{
    bool enabled;

    if (argc < 2)
    {
        console_write("CRT Shader: ");
        console_write_line(crt_is_enabled() ? "ON" : "OFF");

        console_write("GLASS Shader: ");
        console_write_line(glass_is_enabled() ? "ON" : "OFF");

        return;
    }

    if (argc < 3)
    {
        console_write_line(
            "Usage: SHADER CRT|GLASS ON|OFF|TOGGLE");
        return;
    }

    if (console_string_equal(argv[1], "CRT"))
    {
        enabled = crt_is_enabled();

        if (console_string_equal(argv[2], "ON"))
            enabled = true;
        else if (console_string_equal(argv[2], "OFF"))
            enabled = false;
        else if (console_string_equal(argv[2], "TOGGLE"))
            enabled = !enabled;
        else
        {
            console_write_line(
                "Usage: SHADER CRT ON|OFF|TOGGLE");
            return;
        }

        crt_enable(enabled);

        console_write("CRT Shader: ");
        console_write_line(enabled ? "ON" : "OFF");

        return;
    }

    if (console_string_equal(argv[1], "GLASS"))
    {
        enabled = glass_is_enabled();

        if (console_string_equal(argv[2], "ON"))
            enabled = true;
        else if (console_string_equal(argv[2], "OFF"))
            enabled = false;
        else if (console_string_equal(argv[2], "TOGGLE"))
            enabled = !enabled;
        else
        {
            console_write_line(
                "Usage: SHADER GLASS ON|OFF|TOGGLE");
            return;
        }

        glass_enable(enabled);

        console_write("GLASS Shader: ");
        console_write_line(enabled ? "ON" : "OFF");

        return;
    }

    console_write_line(
        "Usage: SHADER CRT|GLASS ON|OFF|TOGGLE");
}

static void console_command_show(int argc, char **argv)
{
    if (argc >= 2 && console_string_equal(argv[1], "PCI"))
    {
        console_command_show_pci(argc, argv);
        return;
    }

    console_write_line("Usage: SHOW PCI [N]");
}
//END PCI // TODO

static void console_command_sound(int argc, char **argv)
{
    if (argc == 1)
    {
        console_write("Sound: ");

        if (sound_is_enabled())
            console_write_line("ON");
        else
            console_write_line("OFF");

        console_write_line(
            "Usage: SOUND [ON|OFF|TOGGLE]");

        return;
    }

    if (argc != 2)
    {
        console_write_line(
            "Usage: SOUND [ON|OFF|TOGGLE]");

        return;
    }

    if (console_string_equal(argv[1], "ON"))
    {
        sound_set_enabled(true);

        console_write_line("Sound: ON");

        return;
    }

    if (console_string_equal(argv[1], "OFF"))
    {
        sound_set_enabled(false);

        console_write_line("Sound: OFF");

        return;
    }

    if (console_string_equal(argv[1], "TOGGLE"))
    {
        sound_toggle();

        if (sound_is_enabled())
            console_write_line("Sound: ON");
        else
            console_write_line("Sound: OFF");

        return;
    }

    console_write_line(
        "Usage: SOUND [ON|OFF|TOGGLE]");
}

static void console_command_fps(int argc, char **argv)
{
    uint32_t fps = 0;
    const char *p;

    if (argc == 1)
    {
        console_write("Target FPS: ");
        console_write_uint(pit_get_fps_target());
        console_write_line("");
        return;
    }

    if (argc != 2)
    {
        console_write_line("Usage: FPS [1-1000]");
        return;
    }

    p = argv[1];

    if (*p == '\0')
    {
        console_write_line("Invalid FPS value.");
        return;
    }

    while (*p != '\0')
    {
        if (*p < '0' || *p > '9')
        {
            console_write_line("Invalid FPS value.");
            return;
        }

        if (fps > (UINT32_MAX - (uint32_t)(*p - '0')) / 10u)
        {
            console_write_line("FPS value out of range (1-1000).");
            return;
        }

        fps = fps * 10u + (uint32_t)(*p - '0');
        ++p;
    }

    if (!pit_set_fps_target(fps))
    {
        console_write_line("FPS must be between 1 and 1000.");
        return;
    }

    console_write("Target FPS set to ");
    console_write_uint(pit_get_fps_target());
    console_write_line("");
}

//BEGIN FAS COMMANDS
static void console_fas_print_status(FAS_Status status)
{
    if (status == FAS_OK)
    {
        console_write_line("FAS: OK");
    }
    else
    {
        console_write("FAS: ERROR: ");
        console_write_line(fas_status_string(status));
    }
}

// Accept decimal or hexadecimal unsigned 64-bit integers. Examples: 1024, 0x400
static bool console_parse_u64(const char *text, uint64_t *value)
{
    uint64_t result = 0u;
    uint32_t base = 10u;
    bool have_digit = false;

    if (text == NULL || value == NULL || *text == '\0')
    {
        return false;
    }

    if (text[0] == '0' &&
        (text[1] == 'x' || text[1] == 'X'))
    {
        base = 16u;
        text += 2;
    }

    while (*text != '\0')
    {
        uint32_t digit;
        char c = *text++;

        if (c >= '0' && c <= '9')
        {
            digit = (uint32_t)(c - '0');
        }
        else if (c >= 'a' && c <= 'f')
        {
            digit = (uint32_t)(c - 'a' + 10);
        }
        else if (c >= 'A' && c <= 'F')
        {
            digit = (uint32_t)(c - 'A' + 10);
        }
        else
        {
            return false;
        }

        if (digit >= base)
        {
            return false;
        }

        if (base == 16u)
        {
            // A left shift by four must not discard high bits.
            if ((result >> 60) != 0u)
            {
                return false;
            }

            result = (result << 4) | digit;
        }
        else
        {

            /*
             * UINT64_MAX / 10 = 1844674407370955161
             * UINT64_MAX % 10 = 5
             *
             * These constants avoid generating __udivdi3.
             */
            if (result > 1844674407370955161ULL || (result == 1844674407370955161ULL && digit > 5u))
            {
                return false;
            }

            result = (result << 3) + (result << 1) + digit;
        }

        have_digit = true;
    }

    if (!have_digit)
    {
        return false;
    }

    *value = result;
    return true;
}

static bool console_fas_parse_id(
    const char *text,
    uint32_t *device_id)
{
    uint64_t value;

    if (!console_parse_u64(text, &value))
    {
        return false;
    }

    if (value >= FAS_MAX_DEVICES)
    {
        return false;
    }

    *device_id = (uint32_t)value;
    return true;
}

static void console_fas_write_u64(uint64_t value)
{
    char buffer[20];
    uint32_t i = 0u;

    do
    {
        buffer[i++] = (char)('0' + (value % 10u));
        value /= 10u;
    }
    while (value != 0u);

    while (i > 0u)
    {
        char character[2];

        character[0] = buffer[--i];
        character[1] = '\0';

        console_write(character);
    }
}


static void console_fas_help(void)
{
    console_write_line("FAS - Flat-Address Storage");
    console_write_line("Usage:");
    console_write_line("  FAS HELP");
    console_write_line("  FAS INIT");
    console_write_line("  FAS TEST");
    console_write_line("  FAS INFO <id>");
    console_write_line("  FAS FORMAT <id> <start> <count>");
    console_write_line("  FAS MOUNT <id>");
    console_write_line("  FAS MOUNT <id> <start>");
    console_write_line("  FAS MOUNT <id> <start> <count>");
    console_write_line("  FAS UNMOUNT <id>");
    console_write_line("  FAS SYNC <id>");
    console_write_line("  FAS LIST <id>");
    console_write_line("  FAS GET <id> <name>");
    console_write_line("  FAS CREATE <id> <name> <size>");
    console_write_line("  FAS READ <id> <o._id> <offset> <len.>");
    console_write_line("  FAS WRITE <id> <o._id> <offset> <data>");
    console_write_line("  FAS DELETE <id> <name>");
    console_write_line("  FAS VERIFY <id> <name>");
    console_write_line("  FAS COPY <src_id> <src_name> <dst_id> <dst_name>");
    console_write_line("");
    console_write_line("(0x prefix) hexadecimal or decimal.");
}

static void console_fas_info(uint32_t device_id)
{
    FAS_DeviceInfo info;
    FAS_Status status = fas_get_device_info(device_id, &info);

    if (status != FAS_OK)
    {
        console_fas_print_status(status);
        return;
    }

    console_write("Device ID: ");
    console_write_uint(info.device_id);
    console_write_line("");

    console_write("Present: ");
    console_write_line(info.present ? "yes" : "no");

    console_write("Writable: ");
    console_write_line(info.writable ? "yes" : "no");

    console_write("Mounted: ");
    console_write_line(info.mounted ? "yes" : "no");

    console_write("Sector size: ");
    console_fas_write_u64(info.sector_size);
    console_write_line(" bytes");

    console_write("Sector count: ");
    console_fas_write_u64(info.sector_count);
    console_write_line("");

    console_write("Capacity: ");
    console_fas_write_u64(info.capacity_bytes);
    console_write_line(" bytes");

    console_write("Region start LBA: ");
    console_fas_write_u64(info.region_start_lba);
    console_write_line("");

    console_write("Region sector count: ");
    console_fas_write_u64(info.region_sector_count);
    console_write_line("");

    console_write("Flags: ");
    console_write_hex(info.flags);
    console_write_line("");
}

static void console_fas_print_object(const FAS_ObjectInfo *info)
{
    console_write("Object ID: ");
    console_fas_write_u64(info->object_id);
    console_write_line("");

    console_write("Name: ");
    console_write_line(info->name);

    console_write("Size: ");
    console_fas_write_u64(info->size_bytes);
    console_write_line(" bytes");

    console_write("Generation: ");
    console_fas_write_u64(info->generation);
    console_write_line("");

    console_write("Extent count: ");
    console_fas_write_u64(info->extent_count);
    console_write_line("");

    console_write("Flags: ");
    console_write_hex(info->flags);
    console_write_line("");
}

static void console_fas_print_hex(const uint8_t *data, uint64_t length)
{
    uint64_t i;

    for (i = 0u; i < length; ++i)
    {
        static const char hex[] = "0123456789ABCDEF";
        char out[3];

        out[0] = hex[data[i] >> 4];
        out[1] = hex[data[i] & 0x0Fu];
        out[2] = '\0';

        console_write(out);

        if (i + 1u < length)
            console_write(" ");
    }

    console_write_line("");
}

static int console_fas_hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';

    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;

    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;

    return -1;
}

static bool console_fas_parse_hex(
    const char *text,
    uint8_t *buffer,
    uint64_t capacity,
    uint64_t *out_length)
{
    uint64_t length = 0u;

    if (text == NULL || buffer == NULL || out_length == NULL)
        return false;

    while (*text != '\0')
    {
        int high;
        int low;

        if (text[0] == '\0' || text[1] == '\0')
            return false;

        high = console_fas_hex_digit(text[0]);
        low = console_fas_hex_digit(text[1]);

        if (high < 0 || low < 0 || length >= capacity)
            return false;

        buffer[length++] = (uint8_t)((high << 4) | low);
        text += 2;
    }

    *out_length = length;
    return length != 0u;
}

static void console_command_fas(int argc, char **argv)
{
    FAS_Status status;
    uint32_t device_id;
    uint64_t start;
    uint64_t count;

    if (argc < 2)
    {
        console_fas_help();
        return;
    }

    if (console_string_equal(argv[1], "HELP"))
    {
        console_fas_help();
        return;
    }

    if (console_string_equal(argv[1], "INIT"))
    {
        if (argc != 2)
        {
            console_write_line("Usage: FAS INIT");
            return;
        }

        status = fas_init();
        console_fas_print_status(status);
        return;
    }

    if (argc < 3)
    {
        console_write_line("Usage: FAS <command> <id>");
        return;
    }

    if (!console_fas_parse_id(argv[2], &device_id))
    {
        console_write_line("FAS: Invalid device ID");
        return;
    }

    if (console_string_equal(argv[1], "INFO"))
    {
        if (argc != 3)
        {
            console_write_line("Usage: FAS INFO <id>");
            return;
        }

        console_fas_info(device_id);
        return;
    }

    if (console_string_equal(argv[1], "FORMAT"))
    {
        if (argc != 5)
        {
            console_write_line("Usage: FAS FORMAT <id> <start> <count>");
            return;
        }

        if (!console_parse_u64(argv[3], &start) ||
            !console_parse_u64(argv[4], &count))
        {
            console_write_line("FAS: Invalid start or count");
            return;
        }

        console_write_line("WARNING: Formatting the selected region.");
        status = fas_format(device_id, start, count);
        console_fas_print_status(status);
        return;
    }

    if (console_string_equal(argv[1], "MOUNT"))
    {
        if (argc == 3)
        {
            status = fas_mount(device_id);
        }
        else if (argc == 4)
        {
            if (!console_parse_u64(argv[3], &start))
            {
                console_write_line("FAS: Invalid start LBA");
                return;
            }

            status = fas_mount_at(device_id, start);
        }
        else if (argc == 5)
        {
            if (!console_parse_u64(argv[3], &start) ||
                !console_parse_u64(argv[4], &count))
            {
                console_write_line("FAS: Invalid start or count");
                return;
            }

            status = fas_mount_region(device_id, start, count);
        }
        else
        {
            console_write_line("Usage: FAS MOUNT <id> [<start> [<count>]]");
            return;
        }

        console_fas_print_status(status);
        return;
    }

    if (console_string_equal(argv[1], "UNMOUNT"))
    {
        if (argc != 3)
        {
            console_write_line("Usage: FAS UNMOUNT <id>");
            return;
        }

        status = fas_unmount(device_id);
        console_fas_print_status(status);
        return;
    }

    if (console_string_equal(argv[1], "SYNC"))
    {
        if (argc != 3)
        {
            console_write_line("Usage: FAS SYNC <id>");
            return;
        }

        status = fas_sync(device_id);
        console_fas_print_status(status);
        return;
    }

    if (console_string_equal(argv[1], "LIST"))
    {
        FAS_ObjectInfo objects[FAS32_CATALOG_ENTRIES];
        uint32_t object_count = 0u;
        uint32_t i;

        if (argc != 3)
        {
            console_write_line("Usage: FAS LIST <id>");
            return;
        }

        status = fas_list(device_id, objects, FAS32_CATALOG_ENTRIES, &object_count);

        if (status != FAS_OK)
        {
            console_fas_print_status(status);
            return;
        }

        console_write("Objects: ");
        console_fas_write_u64(object_count);
        console_write_line("");

        for (i = 0u; i < object_count; ++i)
        {
            console_write("[");
            console_fas_write_u64(objects[i].object_id);
            console_write("] ");
            console_write_line(objects[i].name);
            console_write("    Size: ");
            console_fas_write_u64(objects[i].size_bytes);
            console_write_line(" bytes");
        }

        return;
    }

    if (console_string_equal(argv[1], "GET"))
    {
        FAS_ObjectInfo info;

        if (argc != 4)
        {
            console_write_line("Usage: FAS GET <id> <name>");
            return;
        }

        status = fas_get_info(device_id, argv[3], &info);

        if (status != FAS_OK)
        {
            console_fas_print_status(status);
            return;
        }

        console_fas_print_object(&info);
        return;
    }

    if (console_string_equal(argv[1], "CREATE"))
    {
        uint64_t size;
        uint32_t object_id;

        if (argc != 5)
        {
            console_write_line("Usage: FAS CREATE <id> <name> <size>");
            return;
        }

        if (!console_parse_u64(argv[4], &size))
        {
            console_write_line("FAS: Invalid object size");
            return;
        }

        status = fas_create(device_id, argv[3], size, &object_id);
        console_fas_print_status(status);

        if (status == FAS_OK)
        {
            console_write("Created object ID: ");
            console_fas_write_u64(object_id);
            console_write_line("");
        }

        return;
    }

    if (console_string_equal(argv[1], "READ"))
    {
        uint64_t parsed_id;
        uint64_t offset;
        uint64_t length;
        uint8_t *buffer;

        if (argc != 6)
        {
            console_write_line("Usage: FAS READ <id> <object_id> <offset> <length>");
            return;
        }

        if (!console_parse_u64(argv[3], &parsed_id) ||
            parsed_id == FAS_OBJECT_ID_INVALID ||
            parsed_id > UINT32_MAX ||
            !console_parse_u64(argv[4], &offset) ||
            !console_parse_u64(argv[5], &length))
        {
            console_write_line("FAS: Invalid READ arguments");
            return;
        }

        if (length == 0u || length > 256u)
        {
            console_write_line("FAS: READ length must be between 1 and 256 bytes");
            return;
        }

        buffer = (uint8_t *)pool_alloc((size_t)length);

        if (buffer == NULL)
        {
            console_write_line("FAS: Out of memory");
            return;
        }

        status = fas_read(device_id, (uint32_t)parsed_id, offset, length, buffer);

        if (status == FAS_OK)
            console_fas_print_hex(buffer, length);
        else
            console_fas_print_status(status);

        pool_free(buffer);
        return;
    }

    if (console_string_equal(argv[1], "WRITE"))
    {
        uint64_t parsed_id;
        uint64_t offset;
        uint64_t length;
        uint8_t *buffer;

        if (argc != 6)
        {
            console_write_line("Usage: FAS WRITE <id> <object_id> <offset> <hex_data>");
            console_write_line("Example: FAS WRITE 0 1 0 48656C6C6F");
            return;
        }

        if (!console_parse_u64(argv[3], &parsed_id) ||
            parsed_id == FAS_OBJECT_ID_INVALID ||
            parsed_id > UINT32_MAX ||
            !console_parse_u64(argv[4], &offset))
        {
            console_write_line("FAS: Invalid WRITE arguments");
            return;
        }

        buffer = (uint8_t *)pool_alloc(128u);

        if (buffer == NULL)
        {
            console_write_line("FAS: Out of memory");
            return;
        }

        if (!console_fas_parse_hex(argv[5], buffer, 128u, &length))
        {
            console_write_line("FAS: Data must be non-empty hexadecimal bytes (max 128 bytes)");
            pool_free(buffer);
            return;
        }

        status = fas_write(device_id, (uint32_t)parsed_id, offset, length, buffer);
        console_fas_print_status(status);

        pool_free(buffer);
        return;
    }

    if (console_string_equal(argv[1], "DELETE"))
    {
        if (argc != 4)
        {
            console_write_line("Usage: FAS DELETE <id> <name>");
            return;
        }

        status = fas_delete(device_id, argv[3]);
        console_fas_print_status(status);
        return;
    }

    if (console_string_equal(argv[1], "VERIFY"))
    {
        if (argc != 4)
        {
            console_write_line("Usage: FAS VERIFY <id> <name>");
            return;
        }

        status = fas_verify(device_id, argv[3]);
        console_fas_print_status(status);
        return;
    }

    if (console_string_equal(argv[1], "COPY"))
    {
        uint32_t destination_id;

        if (argc != 6)
        {
            console_write_line("Usage: FAS COPY <src_id> <src_name> <dst_id> <dst_name>");
            return;
        }

        if (!console_fas_parse_id(argv[4], &destination_id))
        {
            console_write_line("FAS: Invalid destination device ID");
            return;
        }

        status = fas_copy(device_id, argv[3], destination_id, argv[5]);
        console_fas_print_status(status);
        return;
    }

    console_write("FAS: Unknown subcommand: ");
    console_write_line(argv[1]);
    console_write_line("Use FAS HELP.");
}
//END FAS COMMANDS

static void console_execute_command(void)
{
    uint32_t old_cursor_x;
    uint32_t old_cursor_y;

    // Cursor currently belongs to the editable command line. About to finish that line, so the old
    // cursor must be erased from the framebuffer by redrawing its underlying cell.
    console_get_input_cursor_position(&old_cursor_x, &old_cursor_y);

    console_mark_dirty(old_cursor_x, old_cursor_y);

    console_input[console_input_length] = '\0';


    console_history_add(console_input);
    console_history_cursor = -1;

    // Commit the editable input position to the terminal output position.
    console_commit_input();

    // Empty command: Just create another prompt.
    if (console_input_length == 0)
    {
        console_reset_input();
        console_new_prompt();

        return;
    }

    char *argv[CONSOLE_MAX_ARGS];

    int argc = console_tokenize(console_input, argv, CONSOLE_MAX_ARGS);

    if (argc == 0)
    {
        console_reset_input();
        console_new_prompt();

        return;
    }

    // Move output to the line below the command.
    console_newline();

    const ConsoleCommand *command = console_find_command(argv[0]);

    if (command != NULL)
    {
        if (console_string_equal(argv[0], "CLEAR"))
        {
            command->handler(argc, argv);

            console_reset_input();

            return;
        }

        command->handler(argc, argv);
    }
    else
    {
        console_write("Unknown Command: ");
        console_write_line(argv[0]);
    }

    // Reset editable input state.
    console_reset_input();

    // Create the next prompt and cursor.
    console_new_prompt();
}

static char console_key_to_char(KeyCode key, bool shift)
{
    switch (key)
    {
        case KEY_A: return shift ? 'A' : 'a';
        case KEY_B: return shift ? 'B' : 'b';
        case KEY_C: return shift ? 'C' : 'c';
        case KEY_D: return shift ? 'D' : 'd';
        case KEY_E: return shift ? 'E' : 'e';
        case KEY_F: return shift ? 'F' : 'f';
        case KEY_G: return shift ? 'G' : 'g';
        case KEY_H: return shift ? 'H' : 'h';
        case KEY_I: return shift ? 'I' : 'i';
        case KEY_J: return shift ? 'J' : 'j';
        case KEY_K: return shift ? 'K' : 'k';
        case KEY_L: return shift ? 'L' : 'l';
        case KEY_M: return shift ? 'M' : 'm';
        case KEY_N: return shift ? 'N' : 'n';
        case KEY_O: return shift ? 'O' : 'o';
        case KEY_P: return shift ? 'P' : 'p';
        case KEY_Q: return shift ? 'Q' : 'q';
        case KEY_R: return shift ? 'R' : 'r';
        case KEY_S: return shift ? 'S' : 's';
        case KEY_T: return shift ? 'T' : 't';
        case KEY_U: return shift ? 'U' : 'u';
        case KEY_V: return shift ? 'V' : 'v';
        case KEY_W: return shift ? 'W' : 'w';
        case KEY_X: return shift ? 'X' : 'x';
        case KEY_Y: return shift ? 'Y' : 'y';
        case KEY_Z: return shift ? 'Z' : 'z';

        case KEY_0: return shift ? ')' : '0';
        case KEY_1: return shift ? '!' : '1';
        case KEY_2: return shift ? '@' : '2';
        case KEY_3: return shift ? '#' : '3';
        case KEY_4: return shift ? '$' : '4';
        case KEY_5: return shift ? '%' : '5';
        case KEY_6: return shift ? '^' : '6';
        case KEY_7: return shift ? '&' : '7';
        case KEY_8: return shift ? '*' : '8';
        case KEY_9: return shift ? '(' : '9';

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

static void console_build_glyph_cache(void)
{
    static const uint8_t stage_colors[CONSOLE_GLOW_STAGE_COUNT] =
    {
        CONSOLE_GLOW_FRESH_COLOR,
        CONSOLE_GLOW_STAGE1_COLOR,
        CONSOLE_GLOW_STAGE2_COLOR,
        CONSOLE_GLOW_STAGE3_COLOR,
        CONSOLE_TEXT_COLOR
    };

    for (uint32_t c = FONT_FIRST_CHAR; c <= FONT_LAST_CHAR; ++c)
    {
        const uint8_t *glyph = &font_table[(c - FONT_FIRST_CHAR) * 8];

        for (uint32_t stage = 0;
             stage < CONSOLE_GLOW_STAGE_COUNT; ++stage)
        {
            uint8_t *cached = console_glyph_cache[stage][c - FONT_FIRST_CHAR];

            for (uint32_t row = 0; row < CONSOLE_CHAR_HEIGHT; ++row)
            {
                uint8_t bits = glyph[row];

                for (uint32_t col = 0; col < CONSOLE_CHAR_WIDTH; ++col)
                {
                    cached[row * CONSOLE_CHAR_WIDTH + col] = (bits & 0x80) ? stage_colors[stage] : CONSOLE_BG_COLOR;
                    bits <<= 1;
                }
            }
        }
    }
}

static void console_update_phosphor_glow(void)
{
    ++console_glow_tick;

    for (uint32_t y = CONSOLE_FIRST_ROW; y < CONSOLE_ROWS; ++y)
    {
        for (uint32_t x = 0; x < CONSOLE_COLUMNS; ++x)
        {
            uint32_t birth = console_cell_birth[y][x];

            if (birth == 0) continue;

            uint32_t age = console_glow_tick - birth;

            // Glow expired. Clear the timestamp so this cell no longer participates in the animation scan.
            if (age >= CONSOLE_GLOW_DURATION_TICKS)
            {
                console_cell_birth[y][x] = 0;
                continue;
            }
            // Still glowing. Mark the cell dirty so its color gets updated.
            console_mark_dirty(x, y);
        }
    }
}

static bool console_allocate_buffers(void)
{
    //WARNING: Allocation failure leaks already allocated buffers; but I don't have kfree() and I don't care...
    console_buffer      = kmalloc(sizeof(*console_buffer) * CONSOLE_ROWS);
    console_glyph_cache = kmalloc(sizeof(*console_glyph_cache) * CONSOLE_GLOW_STAGE_COUNT);
    console_cell_birth  = kmalloc(sizeof(*console_cell_birth) * CONSOLE_ROWS);
    console_dirty       = kmalloc(sizeof(*console_dirty) * CONSOLE_ROWS);
    console_input       = kmalloc(sizeof(*console_input) * CONSOLE_INPUT_MAX);
    console_history     = kmalloc(sizeof(*console_history) * CONSOLE_HISTORY_COUNT);

    if (console_buffer == NULL ||
        console_glyph_cache == NULL ||
        console_cell_birth == NULL ||
        console_dirty == NULL ||
        console_input == NULL ||
        console_history == NULL)
    {
        console_active = false;
        return false;
    }

    return true;
}

void console_init(void)
{
    if (!console_allocate_buffers())
    {
        console_active = false;
        return;
    }

    console_active = true;

    console_cursor_tick = 0;
    console_cursor_visible = true;

    console_glow_tick = 0;

    console_terminal_x = 0;
    console_terminal_y = CONSOLE_FIRST_ROW;

    console_input_cursor = 0;

    console_input_length = 0;
    console_input[0] = '\0';

    console_selection_anchor = 0;
    console_selection_active = false;
    console_mouse_selecting = false;

    console_history_count = 0;
    console_history_cursor = -1;

    console_clear_buffer();

    console_begin_input_line();

    console_build_glyph_cache();
    console_palette_init();

    console_request_full_redraw();
}

bool console_is_active(void)
{
    return console_active;
}

void console_update(void)
{
    if (!console_active)
        return;

    if (mouse_consume_left_press())     console_mouse_selection_begin();

    if (mouse_consume_left_release())   console_mouse_selection_end();

    if (mouse_left_down())              console_mouse_selection_update();

    // Advance phosphor animation. This is deliberately independent of the cursor blink.
    console_update_phosphor_glow();

    ++console_cursor_tick;

    if (console_cursor_tick >= CONSOLE_CURSOR_PERIOD)
    {
        console_cursor_tick = 0;
        console_cursor_visible = !console_cursor_visible;

        console_mark_input_cursor_dirty();
    }
}

static void console_input_delete(void)
{
    if (console_delete_selection())                     return;
    if (console_input_cursor >= console_input_length)   return;

    console_mark_current_input_cursor_dirty();

    for (uint32_t i = console_input_cursor; i < console_input_length - 1; ++i)
    {
        console_input[i] = console_input[i + 1];
    }

    --console_input_length;

    console_input[console_input_length] = '\0';
    console_history_cursor = -1;

    console_redraw_input_line();
}

static void console_string_copy(char *dst, const char *src, uint32_t max_length)
{
    if (dst == NULL || src == NULL || max_length == 0)  return;

    uint32_t i = 0;

    while (i + 1 < max_length && src[i] != '\0')
    {
        dst[i] = src[i];
        ++i;
    }

    dst[i] = '\0';
}

static void console_history_add(const char *input)
{
    if (input == NULL || input[0] == '\0')  return;

    // Don't add duplicate consecutive commands.
    if (console_history_count > 0 && console_string_equal(console_history[console_history_count - 1], input))
    {
        return;
    }

    // History not full: Move existing entries one position down. history[0] = newest ; history[1] = previous ...
    if (console_history_count < CONSOLE_HISTORY_COUNT)
    {
        for (int32_t i = (int32_t)console_history_count; i > 0; --i)
        {
            console_string_copy(console_history[i], console_history[i - 1], CONSOLE_INPUT_MAX);
        }

        console_string_copy(console_history[0], input, CONSOLE_INPUT_MAX);

        ++console_history_count;
        return;
    }

    // History full: Drop the oldest entry.
    for (int32_t i = CONSOLE_HISTORY_COUNT - 1; i > 0; --i)
    {
        console_string_copy(console_history[i], console_history[i - 1], CONSOLE_INPUT_MAX);
    }

    console_string_copy(console_history[0], input, CONSOLE_INPUT_MAX);
}

static void console_set_input(const char *text)
{
    // Save old cursor position before changing input state.
    uint32_t old_x;
    uint32_t old_y;

    console_get_input_cursor_position(&old_x, &old_y);

    console_mark_dirty(old_x, old_y);

    // Copy new input.
    console_string_copy(console_input, text, CONSOLE_INPUT_MAX);

    console_input_length = 0;
    console_selection_anchor = console_input_cursor;
    console_selection_active = false;


    while (console_input[console_input_length] != '\0') ++console_input_length;

    console_input_cursor = console_input_length;

    // Redraw input contents.
    console_redraw_input_line();

    // New cursor position.
    console_mark_current_input_cursor_dirty();
}

static void console_history_previous(void)
{
    if (console_history_count == 0) return;

    if (console_history_cursor < 0)
    {
        console_history_cursor = 0;
    }
    else if ((uint32_t)console_history_cursor + 1 < console_history_count)
    {
        ++console_history_cursor;
    }
    else
    {
        return;
    }

    console_set_input(console_history[console_history_cursor]);
}

static void console_history_next(void)
{
    if (console_history_count == 0) return;
    if (console_history_cursor < 0) return;

    if (console_history_cursor == 0)
    {
        // Moving down from newest history returns to a blank command line.
        console_history_cursor = -1;

        console_set_input("");

        return;
    }

    --console_history_cursor;

    console_set_input(console_history[console_history_cursor]);
}

static void console_input_tab(void)
{
    uint32_t spaces = 4 - (console_input_cursor % 4);   // TAB_SIZE 4

    for (uint32_t i = 0; i < spaces; ++i)
    {
        console_input_insert_char(' ');
    }
}

void console_handle_event(const KeyEvent *event)
{
    if (event == NULL)      return;
    if (!event->pressed)    return;

    switch (event->key)
    {
        case KEY_BACKSPACE:
            console_input_backspace();
            return;

        case KEY_DELETE:
            console_input_delete();
            return;

        case KEY_LEFT:
            console_input_move_left(event->shift);
            return;

        case KEY_RIGHT:
            console_input_move_right(event->shift);
            return;

        case KEY_HOME:
            console_input_move_home(event->shift);
            return;

        case KEY_END:
            console_input_move_end(event->shift);
            return;

        case KEY_UP:
            console_selection_clear();
            console_history_previous();
            return;

        case KEY_DOWN:
            console_selection_clear();
            console_history_next();
            return;

        case KEY_ENTER:
            console_selection_clear();
            console_execute_command();
            return;

        case KEY_ESCAPE:
            console_selection_clear();
            return;

        case KEY_TAB:
            console_selection_clear();
            console_input_tab();
            return;

        default:
            break;
    }

    char c = console_key_to_char(event->key, event->shift);

    if (c != '\0')  console_input_insert_char(c);
}

static void console_render_glyph(
    uint32_t x,
    uint32_t y,
    char c,
    uint8_t stage
)
{
    if ((unsigned char)c < FONT_FIRST_CHAR)  return;
    if ((unsigned char)c > FONT_LAST_CHAR)   return;

    if (stage >= CONSOLE_GLOW_STAGE_COUNT)   stage = CONSOLE_GLOW_STAGE_NORMAL;

    Surface *surface = g_renderer.target;

    if (surface == NULL)    return;

    const uint8_t *glyph = console_glyph_cache[stage][(unsigned char)c - FONT_FIRST_CHAR];

    uint8_t *dst = surface->pixels + y * surface->pitch + x;

    for (uint32_t row = 0; row < CONSOLE_CHAR_HEIGHT; ++row)
    {
        simd_blit8(
            dst,
            glyph + row * CONSOLE_CHAR_WIDTH,
            CONSOLE_CHAR_WIDTH
        );

        dst += surface->pitch;
    }
}

static void console_render_glyph_selected(
    uint32_t x,
    uint32_t y,
    char c)
{
    if ((unsigned char)c < FONT_FIRST_CHAR) return;
    if ((unsigned char)c > FONT_LAST_CHAR)  return;

    Surface *surface = g_renderer.target;

    if (surface == NULL)    return;

    const uint8_t *glyph = &font_table[((unsigned char)c - FONT_FIRST_CHAR) * 8];

    uint8_t pixels[CONSOLE_CHAR_WIDTH];

    uint8_t *dst = surface->pixels + y * surface->pitch + x;

    for (uint32_t row = 0; row < CONSOLE_CHAR_HEIGHT; ++row)
    {
        uint8_t bits = glyph[row];

        for (uint32_t col = 0; col < CONSOLE_CHAR_WIDTH; ++col)
        {
            pixels[col] = (bits & 0x80) ? CONSOLE_TEXT_COLOR : 0;

            bits <<= 1;
        }

        simd_blit8_key(dst, pixels, 0, CONSOLE_CHAR_WIDTH);

        dst += surface->pitch;
    }
}

static void console_render_cell(uint32_t x, uint32_t y)
{
    Surface *surface = g_renderer.target;

    if (surface == NULL)    return;

    uint32_t input_index;

    bool selected = console_get_input_index_at_cell(x, y, &input_index) && console_input_index_selected(input_index);

    if (selected)
    {
        Rect selection =
        {
            .x = x * CONSOLE_CHAR_WIDTH,
            .y = y * CONSOLE_CHAR_HEIGHT,
            .width = CONSOLE_CHAR_WIDTH,
            .height = CONSOLE_CHAR_HEIGHT,
            .color = CONSOLE_SELECTION_COLOR
        };

        renderer_draw_rect(&g_renderer, &selection);

        console_render_glyph_selected(
            x * CONSOLE_CHAR_WIDTH,
            y * CONSOLE_CHAR_HEIGHT,
            console_buffer[y][x]
        );

        return;
    }

    uint8_t stage = console_get_glow_stage(x, y);

    console_render_glyph(
        x * CONSOLE_CHAR_WIDTH,
        y * CONSOLE_CHAR_HEIGHT,
        console_buffer[y][x],
        stage
    );
}

// 8×8 bitmap/mask. The 1 bits mean: Put CONSOLE_MOUSE_COLOR here. The 0 bits mean: Don't touch the destination pixel.
static const uint8_t mouse_cursor[8] =
{
    0x80,  // #
    0xC0,  // ##
    0xE0,  // ###
    0xF0,  // ####
    0xF8,  // #####
    0xC0,  // ##
    0xA0,  // # #
    0x20   //   #
};

static void console_draw_mouse(void)
{
    Surface *surface = g_renderer.target;

    if (surface == NULL)    return;

    int32_t x = mouse_get_x();
    int32_t y = mouse_get_y();

    // mouse_process_packet() clamps the cursor origin so the entire 8x8
    // cursor always fits inside the framebuffer. No renderer-side clamp needed.
    uint8_t *dst = surface->pixels + y * surface->pitch + x;
    uint8_t pixels[8];

    for (uint32_t row = 0; row < 8; ++row)
    {
        uint8_t mask = mouse_cursor[row];

        for (uint32_t px = 0; px < 8; ++px)
        {
            pixels[px] = (mask & (0x80 >> px)) ? CONSOLE_MOUSE_COLOR : 0;
        }

        simd_blit8_key(dst, pixels, 0, 8);

        dst += surface->pitch;
    }
}

static void console_mark_mouse_cell_dirty(int32_t x, int32_t y)
{
    if (x < 0 || y < 0) return;

    uint32_t cell_x = (uint32_t)x / CONSOLE_CHAR_WIDTH;
    uint32_t cell_y = (uint32_t)y / CONSOLE_CHAR_HEIGHT;

    console_mark_dirty(cell_x, cell_y);

    // 8x8 pointer can cross a cell boundary.
    uint32_t right =  (uint32_t)(x + CONSOLE_MOUSE_SIZE - 1) / CONSOLE_CHAR_WIDTH;
    uint32_t bottom = (uint32_t)(y + CONSOLE_MOUSE_SIZE - 1) / CONSOLE_CHAR_HEIGHT;

    console_mark_dirty(right, cell_y);
    console_mark_dirty(cell_x, bottom);
    console_mark_dirty(right, bottom);
}

static void console_update_mouse_dirty(void)
{
    int32_t x = mouse_get_x();
    int32_t y = mouse_get_y();

    if (x == console_previous_mouse_x && y == console_previous_mouse_y)
    {
        return;
    }

    // Redraw the cell(s) underneath the old mouse pointer.
    console_mark_mouse_cell_dirty(
        console_previous_mouse_x,
        console_previous_mouse_y);

    // Also redraw the new underlying cell(s).
    console_mark_mouse_cell_dirty(x, y);

    console_previous_mouse_x = x;
    console_previous_mouse_y = y;
}

void console_draw(void)
{
    if (!console_active)    return;

    console_update_mouse_dirty();

    if (console_full_redraw)
    {
        clear_back_buffer(CONSOLE_BG_COLOR);

        console_full_redraw = false;
        console_mark_all_dirty();
    }

    // User input
    for (uint32_t y = CONSOLE_FIRST_ROW; y < CONSOLE_ROWS; ++y)
    {
        for (uint32_t x = 0; x < CONSOLE_COLUMNS; ++x)
        {
            if (!console_dirty[y][x])   continue;

            console_render_cell(x, y);
            console_dirty[y][x] = 0;
        }
    }

    // Blinking cursor
    if (console_cursor_visible)
    {

        uint32_t cursor_x;
        uint32_t cursor_y;

        console_get_input_cursor_position(&cursor_x, &cursor_y);

        Rect cursor =
        {
            .x = cursor_x * CONSOLE_CHAR_WIDTH,
            .y = cursor_y * CONSOLE_CHAR_HEIGHT,
            .width = 2,
            .height = CONSOLE_CHAR_HEIGHT,
            .color = CONSOLE_CURSOR_COLOR
        };

        renderer_draw_rect(&g_renderer, &cursor);
    }
    // Mouse is an overlay and is therefore drawn last.
    console_draw_mouse();
}
