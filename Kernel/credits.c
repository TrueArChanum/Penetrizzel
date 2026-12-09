
// credits.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "credits.h"

#include <stdint.h>
#include <stdbool.h>

#include "console.h"
#include "framebuffer.h"
#include "vga_palette.h"
#include "renderer.h"
#include "backbuffer.h"
#include "libc_compat.h" // IWYU pragma: keep

#include "avatar_archanum.h"
#include "avatar_archanum_palette.h"

#define CLOWN_ACTIVE 1

#if CLOWN_ACTIVE
#include "avatar_clownacy.h"
#include "avatar_clownacy_palette.h"
#endif

#define CREDITS_SCREEN_WIDTH       FB_WIDTH
#define CREDITS_SCREEN_HEIGHT      FB_HEIGHT

#define CREDITS_DURATION_TICKS     180u

#define CREDITS_BG_COLOR           CONSOLE_BG_COLOR
#define CREDITS_TEXT_COLOR         CONSOLE_TEXT_COLOR

#define CREDITS_MARGIN             4u
#define CREDITS_PADDING            4u

#define CREDITS_WURM_WIDTH         128u
#define CREDITS_WURM_HEIGHT        44u

#define CREDITS_CLOWN_WIDTH        182u
#define CREDITS_CLOWN_HEIGHT       52u

#define CREDITS_CONSOLE_WIDTH      170u
#define CREDITS_CONSOLE_HEIGHT     52u

#define CREDITS_AVATAR_SIZE        24u

#define CREDITS_WURM_X             4u
#define CREDITS_WURM_Y (CREDITS_SCREEN_HEIGHT - CREDITS_WURM_HEIGHT - CREDITS_MARGIN)

#define CREDITS_CLOWN_X            4u
#define CREDITS_CLOWN_Y (CREDITS_SCREEN_HEIGHT - CREDITS_CLOWN_HEIGHT - CREDITS_MARGIN)

#define CREDITS_CONSOLE_X          4u
#define CREDITS_CONSOLE_Y (CREDITS_SCREEN_HEIGHT - CREDITS_CONSOLE_HEIGHT - CREDITS_MARGIN)

#define CREDITS_AVATAR_X (CREDITS_SCREEN_WIDTH - CREDITS_AVATAR_SIZE - CREDITS_MARGIN)
#define CREDITS_AVATAR_Y (CREDITS_SCREEN_HEIGHT - CREDITS_AVATAR_SIZE - CREDITS_MARGIN)

#define CREDITS_CHESS_WIDTH        176u
#define CREDITS_CHESS_HEIGHT       68u

#define CREDITS_CHESS_X            4u
#define CREDITS_CHESS_Y (CREDITS_SCREEN_HEIGHT - CREDITS_CHESS_HEIGHT - CREDITS_MARGIN)


extern Renderer g_renderer;
extern volatile uint32_t g_ticks;

static bool g_credits_visible = false;
static CreditsProgram g_credits_program = CREDITS_PROGRAM_CONSOLE;
static uint32_t g_credits_start = 0;
static bool g_credits_expired = false; // HACK


//BEGIN palette
#define VGA_DAC_WRITE_INDEX             0x3C8
#define VGA_DAC_DATA                    0x3C9

#define CREDITS_ARCHANUM_PALETTE_BASE    208u
#define CREDITS_CLOWNACY_PALETTE_BASE    232u
#define CREDITS_PALETTE_COLORS            24u

void credits_palette_init(void)
{
    uint32_t i;

    for (i = 0; i < CREDITS_PALETTE_COLORS; ++i)
    {
        uint32_t p = i * 3u;

        vga_palette_set(
            (uint8_t)(CREDITS_ARCHANUM_PALETTE_BASE + i),
            avatar_archanum_palette_rgb[p + 0u] >> 2,
            avatar_archanum_palette_rgb[p + 1u] >> 2,
            avatar_archanum_palette_rgb[p + 2u] >> 2
        );
    }

    #if CLOWN_ACTIVE
    for (i = 0; i < CREDITS_PALETTE_COLORS; ++i)
    {
        uint32_t p = i * 3u;

        vga_palette_set(
            (uint8_t)(CREDITS_CLOWNACY_PALETTE_BASE + i),
            avatar_clownacy_palette_rgb[p + 0u] >> 2,
            avatar_clownacy_palette_rgb[p + 1u] >> 2,
            avatar_clownacy_palette_rgb[p + 2u] >> 2
        );
    }
    #endif

}
//END palette


static void credits_draw_background(
    uint16_t x,
    uint16_t y,
    uint16_t width,
    uint16_t height)
{
    clear_back_buffer_rect(
        x,
        y,
        width,
        height,
        CREDITS_BG_COLOR
    );
}

static void credits_draw_text(
    uint16_t x,
    uint16_t y,
    const char *text)
{
    renderer_draw_text(
        &g_renderer,
        x,
        y,
        text,
        CREDITS_TEXT_COLOR
    );
}

static void credits_draw_avatar(
    uint16_t x,
    uint16_t y,
    const uint8_t *pixels,
    bool flip_horizontal)
{
    uint16_t row;

    if (pixels == NULL)
        return;

    for (row = 0; row < CREDITS_AVATAR_SIZE; ++row)
    {
        uint16_t col;

        for (col = 0; col < CREDITS_AVATAR_SIZE; ++col)
        {
            uint16_t source_col = col;

            if (flip_horizontal)
                source_col =
                CREDITS_AVATAR_SIZE - 1u - col;

            uint8_t pixel =
            pixels[
                (uint32_t)row * CREDITS_AVATAR_SIZE +
                source_col
            ];

            if (pixel == 0u)
                continue;

            uint8_t *dst =
            backbuffer_pixel_ptr(
                x + col,
                y + row);

            if (dst != NULL)
                *dst = pixel;
        }
    }
}

static void credits_clear_current(void)
{
    switch (g_credits_program)
    {
        case CREDITS_PROGRAM_CONSOLE:

            clear_back_buffer_rect(
                CREDITS_CONSOLE_X,
                CREDITS_CONSOLE_Y,
                CREDITS_CONSOLE_WIDTH,
                CREDITS_CONSOLE_HEIGHT,
                CREDITS_BG_COLOR
            );

            break;

        case CREDITS_PROGRAM_WURM:

            clear_back_buffer_rect(
                CREDITS_WURM_X,
                CREDITS_WURM_Y,
                CREDITS_WURM_WIDTH,
                CREDITS_WURM_HEIGHT,
                CREDITS_BG_COLOR
            );

            clear_back_buffer_rect(
                CREDITS_AVATAR_X,
                CREDITS_AVATAR_Y,
                CREDITS_AVATAR_SIZE,
                CREDITS_AVATAR_SIZE,
                CREDITS_BG_COLOR
            );

            break;

        case CREDITS_PROGRAM_CHESS:

            clear_back_buffer_rect(
                CREDITS_CHESS_X,
                CREDITS_CHESS_Y,
                CREDITS_CHESS_WIDTH,
                CREDITS_CHESS_HEIGHT,
                CREDITS_BG_COLOR
            );

            clear_back_buffer_rect(
                CREDITS_AVATAR_X,
                CREDITS_AVATAR_Y,
                CREDITS_AVATAR_SIZE,
                CREDITS_AVATAR_SIZE,
                CREDITS_BG_COLOR
            );

            break;

        case CREDITS_PROGRAM_CLOWN:

            clear_back_buffer_rect( // HACK
                0,
                FB_HEIGHT - 64u,
                FB_WIDTH,
                64u,
                0
            );

            break;

        default:
            break;
    }
}

bool credits_take_expired(void)
{
    bool expired = g_credits_expired;

    g_credits_expired = false;

    return expired;
}

void credits_init(void)
{
    g_credits_visible = false;
    g_credits_program = CREDITS_PROGRAM_CONSOLE;
    g_credits_start = 0;
    g_credits_expired = false;
}

void credits_show(CreditsProgram program)
{
    g_credits_program = program;
    g_credits_start = g_ticks;
    g_credits_visible = true;
    g_credits_expired = false;
}

void credits_update(void)
{
    if (!g_credits_visible) return;

    if ((uint32_t)(g_ticks - g_credits_start) >= CREDITS_DURATION_TICKS)
    {
        g_credits_visible = false;
        credits_clear_current();
        g_credits_expired = true;
    }
}

void credits_draw(void)
{
    if (!g_credits_visible) return;

    switch (g_credits_program)
    {
        case CREDITS_PROGRAM_CONSOLE:

            credits_draw_background(
                CREDITS_CONSOLE_X,
                CREDITS_CONSOLE_Y,
                CREDITS_CONSOLE_WIDTH,
                CREDITS_CONSOLE_HEIGHT
            );

            credits_draw_text(
                CREDITS_CONSOLE_X + CREDITS_PADDING,
                CREDITS_CONSOLE_Y + CREDITS_PADDING,
                "Penetrizzel Console:"
            );

            credits_draw_text(
                CREDITS_CONSOLE_X + CREDITS_PADDING,
                CREDITS_CONSOLE_Y + 16u,
                "F1 -> Program Toggle"
            );

            credits_draw_text(
                CREDITS_CONSOLE_X + CREDITS_PADDING,
                CREDITS_CONSOLE_Y + 24u,
                "F2 -> Reset"
            );

            credits_draw_text(
                CREDITS_CONSOLE_X + CREDITS_PADDING,
                CREDITS_CONSOLE_Y + 32u,
                "F3 -> Reboot"
            );

            credits_draw_text(
                CREDITS_CONSOLE_X + CREDITS_PADDING,
                CREDITS_CONSOLE_Y + 40u,
                "F4 -> Shutdown"
            );

            break;

        case CREDITS_PROGRAM_WURM:

            credits_draw_background(
                CREDITS_WURM_X,
                CREDITS_WURM_Y,
                CREDITS_WURM_WIDTH,
                CREDITS_WURM_HEIGHT
            );

            credits_draw_text(
                CREDITS_WURM_X + CREDITS_PADDING,
                CREDITS_WURM_Y + CREDITS_PADDING,
                "WASD   -> D-Pad"
            );

            credits_draw_text(
                CREDITS_WURM_X + CREDITS_PADDING,
                CREDITS_WURM_Y + 16u-2u,
                "ENTER  -> START"
            );

            credits_draw_text(
                CREDITS_WURM_X + CREDITS_PADDING,
                CREDITS_WURM_Y + 24u,
                "ESCAPE -> QUIT"
            );

            credits_draw_text(
                CREDITS_WURM_X + CREDITS_PADDING,
                CREDITS_WURM_Y + 32u,
                "SPACE  -> V12"
            );

            // Credits alrdy shown ingame.

            credits_draw_avatar(
                CREDITS_AVATAR_X,
                CREDITS_AVATAR_Y,
                avatar_archanum_24x24,
                false
            );

            break;

        case CREDITS_PROGRAM_CHESS:

            credits_draw_background(
                CREDITS_CHESS_X,
                CREDITS_CHESS_Y,
                CREDITS_CHESS_WIDTH,
                CREDITS_CHESS_HEIGHT
            );

            credits_draw_text(
                CREDITS_CHESS_X + CREDITS_PADDING,
                CREDITS_CHESS_Y + CREDITS_PADDING,
                "Twilight Chess:"
            );

            credits_draw_text(
                CREDITS_CHESS_X + CREDITS_PADDING,
                CREDITS_CHESS_Y + 16u,
                "F5 -> AI Toggle"
            );

            credits_draw_text(
                CREDITS_CHESS_X + CREDITS_PADDING,
                CREDITS_CHESS_Y + 24u,
                "F6 -> AI Difficulty"
            );

            credits_draw_text(
                CREDITS_CHESS_X + CREDITS_PADDING,
                CREDITS_CHESS_Y + 32u,
                "F7 -> Undo Move"
            );

            credits_draw_text(
                CREDITS_CHESS_X + CREDITS_PADDING,
                CREDITS_CHESS_Y + 40u,
                "F8 -> FEN Input"
            );

            credits_draw_text(
                CREDITS_CHESS_X + CREDITS_PADDING,
                CREDITS_CHESS_Y + 48u,
                "F9 -> Load Test FEN"
            );

            credits_draw_text(
                CREDITS_CHESS_X + CREDITS_PADDING + 42u,
                CREDITS_CHESS_Y + 56u + 1u,
                "made by ArChanum"
            );

            credits_draw_avatar(
                CREDITS_AVATAR_X,
                CREDITS_AVATAR_Y,
                avatar_archanum_24x24,
                true
            );

            break;

        case CREDITS_PROGRAM_CLOWN:


            // credits_draw_background( // ugly
            //     CREDITS_CLOWN_X,
            //     CREDITS_CLOWN_Y,
            //     CREDITS_CLOWN_WIDTH,
            //     CREDITS_CLOWN_HEIGHT
            // );

            #if CLOWN_ACTIVE
            credits_draw_text(
                CREDITS_CLOWN_X + CREDITS_PADDING,
                CREDITS_CLOWN_Y + CREDITS_PADDING,
                "Powered by ClownMDEmu"
            );

            credits_draw_text(
                CREDITS_CLOWN_X + CREDITS_PADDING,
                CREDITS_CLOWN_Y + 16u-1u,
                "WASD  -> D-Pad"
            );

            credits_draw_text(
                CREDITS_CLOWN_X + CREDITS_PADDING,
                CREDITS_CLOWN_Y + 24u+0u,
                "H     -> Start Button"
            );

            credits_draw_text(
                CREDITS_CLOWN_X + CREDITS_PADDING,
                CREDITS_CLOWN_Y + 32u+1u,
                "J,K,L -> A,B,C Buttons"
            );

            credits_draw_text(
                CREDITS_CLOWN_X + CREDITS_PADDING,
                CREDITS_CLOWN_Y + 40u+2u,
                "      made by Clownacy"
            );

            credits_draw_avatar(
                CREDITS_AVATAR_X,
                CREDITS_AVATAR_Y,
                avatar_clownacy_24x24,
                false
            );
            #else
            credits_draw_text(
                CREDITS_CLOWN_X + CREDITS_PADDING,
                CREDITS_CLOWN_Y + CREDITS_PADDING,
                "Emulator disabled"
            );

            credits_draw_text(
                CREDITS_CLOWN_X + CREDITS_PADDING,
                CREDITS_CLOWN_Y + 16u,
                "Plugin not loaded"
            );

            credits_draw_text(
                CREDITS_CLOWN_X + CREDITS_PADDING,
                CREDITS_CLOWN_Y + 24u,
                "       ...     "
            );

            credits_draw_avatar(
                CREDITS_AVATAR_X,
                CREDITS_AVATAR_Y,
                avatar_archanum_24x24,
                true
            );
            #endif

            break;

        default:
            break;
    }
}

void credits_show_application(const char *application_name)
{
    if (application_name == NULL || strcmp(application_name, "CONSOLE") == 0)
        credits_show(CREDITS_PROGRAM_CONSOLE);
    else if (strcmp(application_name, "wurm.pno") == 0)
        credits_show(CREDITS_PROGRAM_WURM);
    else if (strcmp(application_name, "chess.pno") == 0)
        credits_show(CREDITS_PROGRAM_CHESS);
    else if (strcmp(application_name, "clown.pno") == 0)
        credits_show(CREDITS_PROGRAM_CLOWN);
}
