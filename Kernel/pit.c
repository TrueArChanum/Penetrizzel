
// pit.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include <stdbool.h>
#include <stdint.h>

#include "pit.h"
#include "cpu.h"
#include "kernel.h"

volatile uint32_t g_ticks = 0;

void init_pit(void)
{
    uint16_t divisor = PIT_TICK_DIVISOR;

    cpu_out8(0x43, 0x36);

    cpu_out8(0x40, divisor & 0xFF);
    cpu_out8(0x40, divisor >> 8);
}

//BEGIN FPS Setter
volatile uint32_t g_fps_target_rate = FPS_DEFAULT;  // 60 = default
static uint32_t tick_accum = 0;

uint32_t pit_get_fps_target(void)
{
    return g_fps_target_rate;
}

int pit_set_fps_target(uint32_t fps)
{
    if (fps < FPS_TARGET_MIN || fps > FPS_TARGET_MAX)
        return 0;

    cpu_cli();

    g_fps_target_rate = fps;
    tick_accum = 0;

    cpu_sti();

    return 1;
}
//END FPS Setter

// WARNING 🪓 IRQ handlers should stay short! ⚔️
void irq0_handler_c(void)
{
    usb_work_pending = true;            // 🖱️ + ⌨️

    tick_accum += g_fps_target_rate;    // 1 to 1000 FPS, depending on settings

    if (tick_accum >= USB_POLLING_RATE) // 1000 hz
    {
        tick_accum -= USB_POLLING_RATE;
        ++g_ticks;
    }
}

//BEGIN Performance Stuff
void pit_sleep_ticks(uint32_t ticks)    // sleep frames
{
    uint32_t start;

    if (ticks == 0u)
        return;

    start = g_ticks;

    while ((uint32_t)(g_ticks - start) < ticks)
    {
        cpu_cli();

        if ((uint32_t)(g_ticks - start) < ticks)
        {
            cpu_sti_hlt();
        }
        else
        {
            cpu_sti();
        }
    }
}

// WARNING ⏱️ Measure PIT clocks between two samples.
// This assumes the interval is shorter than one complete PIT period, so the counter can wrap at most once.
uint32_t pit_elapsed(uint16_t start, uint16_t end)
{
    if (start >= end)
    {   // Normal case: PIT counts downward.
        return (uint32_t)(start - end);
    }

    // Counter wrapped/reloaded once.
    return (uint32_t)start + (uint32_t)(PIT_TICK_DIVISOR - end);
}

uint16_t pit_read_counter(void)
{
    uint8_t lo;
    uint8_t hi;

    // Latch channel 0 counter. 0x00 = channel 0 latch count value
    cpu_out8(0x43, 0x00);

    lo = cpu_in8(0x40);
    hi = cpu_in8(0x40);

    return ((uint16_t)hi << 8) | lo;
}
//END Performance Stuff

