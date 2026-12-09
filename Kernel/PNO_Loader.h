
// PNO_Loader.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef PNO_LOADER_H
#define PNO_LOADER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "PNO_ABI.h"
#include "PNO_Format.h"

#define PNO_LOADER_DEFAULT_MAX_FILE_SIZE  (2u * 1024u * 1024u)
#define PNO_LOADER_DEFAULT_MAX_IMAGE_SIZE (2u * 1024u * 1024u)

typedef enum
{
    PNO_LOADER_OK = 0,
    PNO_LOADER_ERR_ARGUMENT,
    PNO_LOADER_ERR_NOT_INITIALIZED,
    PNO_LOADER_ERR_NOT_FOUND,
    PNO_LOADER_ERR_FAS,
    PNO_LOADER_ERR_MEMORY,
    PNO_LOADER_ERR_FORMAT,
    PNO_LOADER_ERR_CAPABILITY,
    PNO_LOADER_ERR_IMPORT,
    PNO_LOADER_ERR_UNSUPPORTED_RESOURCE,
    PNO_LOADER_ERR_ENTRY,
    PNO_LOADER_ERR_PROGRAM_API,
    PNO_LOADER_ERR_PROGRAM_INIT,
    PNO_LOADER_ERR_STATE
} PNO_LoaderStatus;

typedef struct
{
    uint8_t *image;
    uint32_t image_size;
    PNO_EntryFn entry;
    FAS_ProgramAPI program_api;
    void *program_state;
    bool entry_called;
    bool initialized;
    bool active;
} PNO_LoadedProgram;

void PNO_LoaderDefaultLimits(PNO_ValidationLimits *limits);
PNO_LoaderStatus PNO_LoadFromFAS(
    uint32_t device_id,
    const char *object_name,
    const KernelServices *services,
    const PNO_ValidationLimits *limits,
    PNO_LoadedProgram *loaded
);
PNO_LoaderStatus PNO_ProgramUpdate(PNO_LoadedProgram *loaded, uint32_t delta_ticks);
PNO_LoaderStatus PNO_ProgramHandleEvent(PNO_LoadedProgram *loaded, const PNO_Event *event);
PNO_LoaderStatus PNO_ProgramActivate(PNO_LoadedProgram *loaded);
PNO_LoaderStatus PNO_ProgramDeactivate(PNO_LoadedProgram *loaded);
PNO_LoaderStatus PNO_Unload(PNO_LoadedProgram *loaded);
const char *PNO_LoaderStatusString(PNO_LoaderStatus status);

#endif
