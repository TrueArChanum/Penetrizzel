
// kernel.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef KERNEL_H
#define KERNEL_H

#include <stdint.h>
#include <stdbool.h>

#include "ProgramManager.h"

#define CONSOLE_ACTIVE      1
#define BLASTMASTER_ENABLED 0    // WARNING: Instant regret if you turn this on! xD  BUG Earbleeder does work in QEMU+BIOS, but not QEMU+UEFI?


extern ProgramState g_program; // for ACPI.c

// Entry point called from the assembly bootstrap (entry.asm).
void kernel_start(void);

// Main kernel loop.
void kernel_main(void);

// program query
bool program_is_clown(void);
void program_audio_deactivate(ProgramState program);

extern volatile bool usb_work_pending;

// linker.ld Stuff
extern uint8_t __kernel_start;
extern uint8_t __bss_start;
extern uint8_t __bss_end;
extern uint8_t kernel_end;

// SOUND toggle
bool sound_is_enabled(void);
void sound_set_enabled(bool enabled);
void sound_toggle(void);

//HACK for higher FPS
void usb_service_pending_HACK(void);

#endif // KERNEL_H
