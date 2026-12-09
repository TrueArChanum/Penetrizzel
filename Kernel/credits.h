
// credits.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef CREDITS_H
#define CREDITS_H

#include <stdint.h>
#include <stdbool.h>

typedef enum
{
    CREDITS_PROGRAM_CONSOLE = 0,
    CREDITS_PROGRAM_WURM,
    CREDITS_PROGRAM_CHESS,
    CREDITS_PROGRAM_CLOWN

} CreditsProgram;


void credits_init(void);
void credits_palette_init(void);
void credits_show(CreditsProgram program);
void credits_update(void);
void credits_draw(void);

bool credits_take_expired(void); // HACK

void credits_show_application(const char *application_name);

#endif
