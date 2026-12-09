
// pit.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef PIT_H
#define PIT_H

#include <stdint.h>

/*
TODO three separate concepts in da kernel that currently share one timing mechanism:
PIT hardware IRQ frequency > how often IRQ0 fires.
Kernel frame/update frequency > how often program_update() runs.
USB polling frequency > how often usb_poll() gets CPU time.
These should be independent...
*/

#define PIT_BASE_FREQUENCY 1193182u
#define PIT_TICK_DIVISOR      1193u // ~1000 hz for faster USB polling; WARNING xhci_delay_1ms() in xHCI.c uses a modulo counter! WARNING: PIT divisors <= 1000 currently cause kernel hangs BUG.
#define USB_POLLING_RATE      1000u

#define FPS_TARGET_MIN           1u
#define FPS_TARGET_MAX        1000u

#define FPS_DEFAULT             60u

extern volatile uint32_t g_ticks;
extern volatile uint32_t g_fps_target_rate;

void init_pit(void);

uint32_t pit_get_fps_target(void);
int pit_set_fps_target(uint32_t fps);

void pit_sleep_ticks(uint32_t ticks);

void irq0_handler_c(void);

uint16_t pit_read_counter(void);
uint32_t pit_elapsed(uint16_t start, uint16_t end);

#endif
