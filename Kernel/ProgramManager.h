
// ProgramManager.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef PROGRAM_MANAGER_H
#define PROGRAM_MANAGER_H

#include <stdbool.h>
#include <stdint.h>

#include "PNO_ABI.h"
#include "PNO_Loader.h"

#define PROGRAM_MANAGER_MAX_APPLICATIONS 32u
#define PROGRAM_MANAGER_DEFAULT_MAX_LOADED 3u
#define PROGRAM_MANAGER_NAME_BYTES 32u

typedef enum
{
    PROGRAM_CONSOLE = 0,
    PROGRAM_APPLICATION = 1
} ProgramState;

typedef enum
{
    PM_OK = 0,
    PM_ERR_ARGUMENT,
    PM_ERR_NOT_INITIALIZED,
    PM_ERR_FAS,
    PM_ERR_TOO_MANY_APPLICATIONS,
    PM_ERR_NOT_FOUND,
    PM_ERR_ALREADY_LOADED,
    PM_ERR_NOT_LOADED,
    PM_ERR_NO_LOAD_SLOT,
    PM_ERR_LOADER,
    PM_ERR_STATE,
    PM_ERR_SWITCH_BLOCKED,
    PM_ERR_CONSOLE_ACTIVE
} ProgramManagerStatus;

typedef struct
{
    uint32_t fas_device_id;
    const KernelServices *services;
    const PNO_ValidationLimits *limits;
    uint32_t max_loaded;
    void *context;
    void (*console_update)(void *context);
    bool (*can_switch)(void *context);
    void (*active_changed)(void *context, const char *old_name, const char *new_name);
} ProgramManagerConfig;

typedef struct
{
    char name[PROGRAM_MANAGER_NAME_BYTES];
    uint32_t object_id;
    uint64_t size_bytes;
    uint64_t generation;
    uint32_t flags;
    bool loaded;
    bool active;
} ProgramManagerApplicationInfo;

extern ProgramState g_program;

ProgramManagerStatus ProgramManager_Init(const ProgramManagerConfig *config);
ProgramManagerStatus ProgramManager_Discover(void);
ProgramManagerStatus ProgramManager_Load(const char *object_name, bool activate);
ProgramManagerStatus ProgramManager_Activate(const char *object_name);
ProgramManagerStatus ProgramManager_ActivateConsole(void);
ProgramManagerStatus ProgramManager_Unload(const char *object_name);
ProgramManagerStatus ProgramManager_SwitchNext(void);
ProgramManagerStatus ProgramManager_Update(uint32_t delta_ticks);
ProgramManagerStatus ProgramManager_DispatchEvent(const PNO_Event *event);
ProgramManagerStatus ProgramManager_Shutdown(void);
ProgramManagerStatus ProgramManager_RequestExit(void);

ProgramState ProgramManager_GetActive(void);
const char *ProgramManager_GetActiveName(void);
bool ProgramManager_IsConsoleActive(void);
bool ProgramManager_IsActiveName(const char *object_name);
bool ProgramManager_IsLoaded(const char *object_name);
uint32_t ProgramManager_GetDiscoveredCount(void);
uint32_t ProgramManager_GetLoadedCount(void);
bool ProgramManager_GetApplicationInfo(uint32_t index, ProgramManagerApplicationInfo *info);
PNO_LoaderStatus ProgramManager_GetLastLoaderStatus(void);
const char *ProgramManager_StatusString(ProgramManagerStatus status);

#endif
