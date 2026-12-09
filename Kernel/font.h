
// font.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef FONT_H
#define FONT_H

#include <stdint.h>

/*
 * 8x8 bitmap font
 *
 * ASCII range:
 *
 * 32 - 127
 *
 * Each character:
 *
 * 8 bytes
 *
 * One bit per pixel.
 *
 */

#define FONT_FIRST_CHAR 32
#define FONT_LAST_CHAR  127

#define FONT_GLYPH_SIZE 8

#define FONT_COUNT (FONT_LAST_CHAR - FONT_FIRST_CHAR + 1)

extern const uint8_t font_table[FONT_COUNT * FONT_GLYPH_SIZE];



//BEGIN 🌟 special glyphs
#define FONT_SPECIAL_SPIKY_BALL  0
#define FONT_SPECIAL_HEART       1

#define FONT_SPECIAL_COUNT       2

extern const uint8_t font_special_table[FONT_SPECIAL_COUNT * FONT_GLYPH_SIZE];
//END 🌟 special glyphs



#endif
