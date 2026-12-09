
// PNOConsoleCommands.h // TODO move this back into console.h & .c? without the C++ crap

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef PNO_CONSOLE_COMMANDS_H
#define PNO_CONSOLE_COMMANDS_H

#include "ProgramManager.h"  // IWYU pragma: keep

#ifdef __cplusplus
extern "C" {
    #endif

    typedef void (*PNOConsoleWriteLineFn)(const char *text);

    void PNOConsoleCommands_Init(PNOConsoleWriteLineFn write_line);

    void PNOConsoleCommand_APPS(int argc, char **argv);
    void PNOConsoleCommand_RESCAN(int argc, char **argv);
    void PNOConsoleCommand_RUN(int argc, char **argv);
    void PNOConsoleCommand_KILL(int argc, char **argv);

    #ifdef __cplusplus
}
#endif

#endif
