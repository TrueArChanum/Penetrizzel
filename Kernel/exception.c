
// exception.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "backbuffer.h"
#include "framebuffer.h"
#include "renderer.h"
#include <stdint.h>

volatile uint32_t exception_count = 0;

// Prototypes
void exception_handler_c(
    uint32_t vector,
    uint32_t error,
    uint32_t eip,
    uint32_t cs,
    uint32_t eflags);

void unexpected_interrupt_c(
    uint32_t vector);

void exception_handler_c(
    uint32_t vector,
    uint32_t error,
    uint32_t eip,
    uint32_t cs,
    uint32_t eflags)
{


    clear_back_buffer(0);

    exception_count++;

    char buffer[32];

    uint32_t n = exception_count;
    int i = 0;

    if (n == 0)
    {
        buffer[i++] = '0';
    }
    else
    {
        char tmp[16];
        int j = 0;

        while (n > 0)
        {
            tmp[j++] = '0' + (n % 10);
            n /= 10;
        }

        while (j > 0)
        {
            buffer[i++] = tmp[--j];
        }
    }

    buffer[i] = '\0';

    renderer_draw_text(
        &g_renderer,
        10,
        20,
        "EXCEPTION",
        15);

    renderer_draw_text(
        &g_renderer,
        10,
        40,
        "VECTOR:",
        15);

    renderer_draw_hex(
        &g_renderer,
        100,
        40,
        vector,
        15);

    renderer_draw_text(
        &g_renderer,
        10,
        60,
        "ERROR:",
        15);

    renderer_draw_hex(
        &g_renderer,
        100,
        60,
        error,
        15);

    renderer_draw_text(
        &g_renderer,
        10,
        80,
        "EIP:",
        15);

    renderer_draw_hex(
        &g_renderer,
        100,
        80,
        eip,
        15);

    renderer_draw_text(
        &g_renderer,
        10,
        100,
        "CS:",
        15);

    renderer_draw_hex(
        &g_renderer,
        100,
        100,
        cs,
        15);

    renderer_draw_text(
        &g_renderer,
        10,
        120,
        "EFLAGS:",
        15);

    renderer_draw_hex(
        &g_renderer,
        100,
        120,
        eflags,
        15);

    renderer_draw_text(
        &g_renderer,
        10,
        140,
        "COUNT:",
        15);

    renderer_draw_text(
        &g_renderer,
        100,
        140,
        buffer,
        15);

    framebuffer_present(&g_framebuffer, &g_backbuffer);

}

void unexpected_interrupt_c(uint32_t vector)
{

    (void)vector; //unused atm

    renderer_draw_text(
        &g_renderer,
        10,
        60,
        "UNEXPECTED INTERRUPT",
        15);

    framebuffer_present(
        &g_framebuffer,
        &g_backbuffer);

    //for(;;);
    // returns
}
