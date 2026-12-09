
// console.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef CONSOLE_H
#define CONSOLE_H

#include "keyboard.h"
#include <stdbool.h>
#include <stdint.h>

#define CONSOLE_BG_COLOR        64
#define CONSOLE_TEXT_COLOR      65

/*
NOTE:
console_buffer
30 × 41
= 1,230 bytes

console_cell_birth
30 × 40 × 4
= 4,800 bytes

console_dirty
30 × 40
= 1,200 bytes

console_input
33 bytes

console_history
8 × 33
= 264 bytes

The glyph cache
5 × 96 × 64
= 30,720 bytes
*/

void console_init(void);

void console_update(void);
void console_draw(void);

bool console_is_active(void);

void console_handle_event(const KeyEvent *event);

void console_request_full_redraw(void);

void console_putchar(char c); // for kprintf()

void console_write_line(const char *text);

#endif
