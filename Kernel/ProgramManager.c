
// ProgramManager.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "ProgramManager.h"

#include <stddef.h>
#include <string.h>

#include "FAS_32.h"

#ifndef PROGRAM_MANAGER_FAS_SCAN_CAPACITY
#define PROGRAM_MANAGER_FAS_SCAN_CAPACITY FAS_MAX_OBJECTS
#endif

typedef struct
{
    ProgramManagerApplicationInfo info;
    PNO_LoadedProgram program;
    bool exit_requested;

} ProgramManagerEntry;

static ProgramManagerEntry g_applications[PROGRAM_MANAGER_MAX_APPLICATIONS];
static FAS_ObjectInfo g_fas_scan[PROGRAM_MANAGER_FAS_SCAN_CAPACITY];
static KernelServices g_services;
static PNO_ValidationLimits g_limits;
static ProgramManagerConfig g_config;
static uint32_t g_application_count;
static uint32_t g_loaded_count;
static uint32_t g_max_loaded;
static int32_t g_active_index = -1;
static bool g_initialized;
static PNO_LoaderStatus g_last_loader_status = PNO_LOADER_OK;
static int32_t g_callback_index = -1;

ProgramState g_program = PROGRAM_CONSOLE;

static bool pm_name_equal(const char *a, const char *b)
{
    size_t i;

    if (a == NULL || b == NULL)
        return false;

    for (i = 0u; i < PROGRAM_MANAGER_NAME_BYTES; ++i)
    {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];

        if (ca >= (unsigned char)'A' && ca <= (unsigned char)'Z')
            ca = (unsigned char)(ca + ('a' - 'A'));
        if (cb >= (unsigned char)'A' && cb <= (unsigned char)'Z')
            cb = (unsigned char)(cb + ('a' - 'A'));

        if (ca != cb)
            return false;
        if (ca == 0u)
            return true;
    }

    return false;
}

static bool pm_has_pno_extension(const char *name)
{
    size_t length = 0u;

    if (name == NULL)
        return false;

    while (length < PROGRAM_MANAGER_NAME_BYTES && name[length] != '\0')
        ++length;

    if (length < 5u || length >= PROGRAM_MANAGER_NAME_BYTES)
        return false;

    return name[length - 4u] == '.' &&
        (name[length - 3u] == 'p' || name[length - 3u] == 'P') &&
        (name[length - 2u] == 'n' || name[length - 2u] == 'N') &&
        (name[length - 1u] == 'o' || name[length - 1u] == 'O');
}

static int32_t pm_find_application(const char *name)
{
    uint32_t i;

    if (name == NULL)
        return -1;

    for (i = 0u; i < g_application_count; ++i)
    {
        if (pm_name_equal(g_applications[i].info.name, name))
            return (int32_t)i;
    }

    return -1;
}

static int32_t pm_find_next_loaded(uint32_t start_index)
{
    uint32_t i;

    for (i = start_index; i < g_application_count; ++i)
    {
        if (g_applications[i].info.loaded)
            return (int32_t)i;
    }

    return -1;
}

static const char *pm_name_for_index(int32_t index)
{
    if (index < 0)
        return "CONSOLE";

    if ((uint32_t)index >= g_application_count)
        return "CONSOLE";

    return g_applications[index].info.name;
}

static void pm_publish_active(int32_t index)
{
    int32_t old_index = g_active_index;
    const char *old_name = pm_name_for_index(old_index);
    const char *new_name = pm_name_for_index(index);

    if (old_index >= 0)
        g_applications[old_index].info.active = false;
    if (index >= 0)
        g_applications[index].info.active = true;

    g_active_index = index;
    g_program = index < 0 ? PROGRAM_CONSOLE : PROGRAM_APPLICATION;

    if (g_config.active_changed != NULL && !pm_name_equal(old_name, new_name))
        g_config.active_changed(g_config.context, old_name, new_name);
}

static ProgramManagerStatus pm_activate_index(int32_t index)
{
    int32_t old_index = g_active_index;
    PNO_LoaderStatus loader_status;

    if (index >= 0 && ((uint32_t)index >= g_application_count ||
        !g_applications[index].info.loaded))
        return PM_ERR_NOT_LOADED;

    if (index == old_index)
        return PM_OK;

    if (g_config.can_switch != NULL && !g_config.can_switch(g_config.context))
        return PM_ERR_SWITCH_BLOCKED;

    if (old_index >= 0)
    {
        loader_status = PNO_ProgramDeactivate(&g_applications[old_index].program);
        if (loader_status != PNO_LOADER_OK)
        {
            g_last_loader_status = loader_status;
            return PM_ERR_LOADER;
        }
    }

    if (index >= 0)
    {
        loader_status = PNO_ProgramActivate(&g_applications[index].program);
        if (loader_status != PNO_LOADER_OK)
        {
            g_last_loader_status = loader_status;

            if (old_index >= 0)
                (void)PNO_ProgramActivate(&g_applications[old_index].program);

            return PM_ERR_LOADER;
        }
    }

    pm_publish_active(index);
    return PM_OK;
}

ProgramManagerStatus ProgramManager_Init(const ProgramManagerConfig *config)
{
    if (config == NULL || config->services == NULL)
        return PM_ERR_ARGUMENT;

    if (g_initialized)
        return PM_ERR_STATE;

    if (PNO_ABI_ValidateServices(config->services) != PNO_ABI_OK)
        return PM_ERR_ARGUMENT;

    memset(g_applications, 0, sizeof(g_applications));
    memset(g_fas_scan, 0, sizeof(g_fas_scan));
    memset(&g_services, 0, sizeof(g_services));
    memset(&g_limits, 0, sizeof(g_limits));
    memset(&g_config, 0, sizeof(g_config));

    {
        size_t copy_size = config->services->struct_size;

        if (copy_size > sizeof(g_services))
            copy_size = sizeof(g_services);

        memcpy(&g_services, config->services, copy_size);
    }

    g_config = *config;
    g_config.services = &g_services;

    if (config->limits != NULL)
        g_limits = *config->limits;
    else
        PNO_LoaderDefaultLimits(&g_limits);

    g_config.limits = &g_limits;
    g_max_loaded = config->max_loaded;

    if (g_max_loaded == 0u)
        g_max_loaded = PROGRAM_MANAGER_DEFAULT_MAX_LOADED;
    if (g_max_loaded > PROGRAM_MANAGER_MAX_APPLICATIONS)
        g_max_loaded = PROGRAM_MANAGER_MAX_APPLICATIONS;

    g_application_count = 0u;
    g_loaded_count = 0u;
    g_active_index = -1;
    g_callback_index = -1;
    g_program = PROGRAM_CONSOLE;
    g_last_loader_status = PNO_LOADER_OK;
    g_initialized = true;

    return PM_OK;
}

ProgramManagerStatus ProgramManager_Discover(void)
{
    FAS_Status fas_status;
    uint32_t found = 0u;
    uint32_t i;
    uint32_t stored = 0u;

    if (!g_initialized)
        return PM_ERR_NOT_INITIALIZED;

    if (g_loaded_count != 0u)
        return PM_ERR_STATE;

    memset(g_applications, 0, sizeof(g_applications));
    g_application_count = 0u;

    fas_status = fas_list(g_config.fas_device_id, g_fas_scan,
        PROGRAM_MANAGER_FAS_SCAN_CAPACITY, &found);
    if (fas_status != FAS_OK)
        return PM_ERR_FAS;

    for (i = 0u; i < found; ++i)
    {
        ProgramManagerEntry *entry;

        if (!pm_has_pno_extension(g_fas_scan[i].name))
            continue;

        if (stored >= PROGRAM_MANAGER_MAX_APPLICATIONS)
            return PM_ERR_TOO_MANY_APPLICATIONS;

        entry = &g_applications[stored];
        memcpy(entry->info.name, g_fas_scan[i].name, sizeof(entry->info.name));
        entry->info.name[PROGRAM_MANAGER_NAME_BYTES - 1u] = '\0';
        entry->info.object_id = g_fas_scan[i].object_id;
        entry->info.size_bytes = g_fas_scan[i].size_bytes;
        entry->info.generation = g_fas_scan[i].generation;
        entry->info.flags = g_fas_scan[i].flags;
        entry->info.loaded = false;
        entry->info.active = false;
        ++stored;
    }

    g_application_count = stored;
    return PM_OK;
}

ProgramManagerStatus ProgramManager_Load(const char *object_name, bool activate)
{
    int32_t index;
    PNO_LoaderStatus loader_status;

    if (!g_initialized)
        return PM_ERR_NOT_INITIALIZED;

    if (object_name == NULL)
        return PM_ERR_ARGUMENT;

    index = pm_find_application(object_name);

    if (index < 0)
        return PM_ERR_NOT_FOUND;
    if (g_applications[index].info.loaded)
        return PM_ERR_ALREADY_LOADED;
    if (g_loaded_count >= g_max_loaded)
        return PM_ERR_NO_LOAD_SLOT;

    loader_status = PNO_LoadFromFAS(g_config.fas_device_id,
        g_applications[index].info.name, &g_services, &g_limits,
        &g_applications[index].program);

    g_last_loader_status = loader_status;

    if (loader_status != PNO_LOADER_OK)
        return PM_ERR_LOADER;

    g_applications[index].info.loaded = true;
    g_applications[index].exit_requested = false;

    ++g_loaded_count;

    if (activate)
    {
        ProgramManagerStatus status = pm_activate_index(index);
        if (status != PM_OK)
        {
            (void)PNO_Unload(&g_applications[index].program);
            memset(&g_applications[index].program, 0, sizeof(g_applications[index].program));

            g_applications[index].info.loaded = false;
            --g_loaded_count;

            return status;
        }
    }

    return PM_OK;
}

ProgramManagerStatus ProgramManager_Activate(const char *object_name)
{
    int32_t index;

    if (!g_initialized)
        return PM_ERR_NOT_INITIALIZED;
    if (object_name == NULL)
        return PM_ERR_ARGUMENT;

    index = pm_find_application(object_name);
    if (index < 0)
        return PM_ERR_NOT_FOUND;

    return pm_activate_index(index);
}

ProgramManagerStatus ProgramManager_ActivateConsole(void)
{
    if (!g_initialized)
        return PM_ERR_NOT_INITIALIZED;

    return pm_activate_index(-1);
}

static ProgramManagerStatus pm_unload_index(int32_t index, bool force_exit)
{
    PNO_LoaderStatus loader_status;

    if (!g_initialized)
        return PM_ERR_NOT_INITIALIZED;

    if (index < 0 || (uint32_t)index >= g_application_count)
        return PM_ERR_NOT_FOUND;

    if (!g_applications[index].info.loaded)
        return PM_ERR_NOT_LOADED;

    if (g_active_index == index)
    {
        if (force_exit)
        {
            loader_status = PNO_ProgramDeactivate(&g_applications[index].program);
            g_last_loader_status = loader_status;

            if (loader_status != PNO_LOADER_OK)
                return PM_ERR_LOADER;

            pm_publish_active(-1);
        }
        else
        {
            ProgramManagerStatus switch_status = ProgramManager_ActivateConsole();

            if (switch_status != PM_OK)
                return switch_status;
        }
    }

    loader_status = PNO_Unload(&g_applications[index].program);
    g_last_loader_status = loader_status;

    if (loader_status != PNO_LOADER_OK)
        return PM_ERR_LOADER;

    memset(&g_applications[index].program, 0, sizeof(g_applications[index].program));
    g_applications[index].info.loaded = false;
    g_applications[index].info.active = false;
    g_applications[index].exit_requested = false;

    if (g_loaded_count != 0u)
        --g_loaded_count;

    return PM_OK;
}

ProgramManagerStatus ProgramManager_Unload(const char *object_name)
{
    int32_t index;

    if (!g_initialized)
        return PM_ERR_NOT_INITIALIZED;

    if (object_name == NULL)
        return PM_ERR_ARGUMENT;

    index = pm_find_application(object_name);

    if (index < 0)
        return PM_ERR_NOT_FOUND;

    return pm_unload_index(index, false);
}

ProgramManagerStatus ProgramManager_SwitchNext(void)
{
    int32_t next_index;

    if (!g_initialized)
        return PM_ERR_NOT_INITIALIZED;

    if (g_active_index < 0)
    {
        next_index = pm_find_next_loaded(0u);
        if (next_index < 0)
            return PM_ERR_NOT_LOADED;
        return pm_activate_index(next_index);
    }

    next_index = pm_find_next_loaded((uint32_t)g_active_index + 1u);
    if (next_index >= 0)
        return pm_activate_index(next_index);

    return ProgramManager_ActivateConsole();
}

static ProgramManagerStatus pm_process_exit_request(int32_t index)
{
    if (index < 0 || (uint32_t)index >= g_application_count)
        return PM_ERR_STATE;

    if (!g_applications[index].info.loaded || !g_applications[index].exit_requested)
        return PM_OK;

    return pm_unload_index(index, true);
}

ProgramManagerStatus ProgramManager_Update(uint32_t delta_ticks)
{
    PNO_LoaderStatus loader_status;
    ProgramManagerStatus exit_status;
    int32_t index;

    if (!g_initialized)
        return PM_ERR_NOT_INITIALIZED;

    index = g_active_index;

    if (index < 0)
    {
        if (g_config.console_update != NULL)
            g_config.console_update(g_config.context);
        return PM_OK;
    }

    if (g_applications[index].exit_requested)
    {
        exit_status = pm_process_exit_request(index);
        if (exit_status != PM_ERR_SWITCH_BLOCKED)
            return exit_status;
    }

    g_callback_index = index;
    loader_status = PNO_ProgramUpdate(&g_applications[index].program, delta_ticks);
    g_callback_index = -1;

    g_last_loader_status = loader_status;

    if (loader_status != PNO_LOADER_OK)
        return PM_ERR_LOADER;

    if (g_applications[index].exit_requested)
    {
        exit_status = pm_process_exit_request(index);
        if (exit_status != PM_ERR_SWITCH_BLOCKED)
            return exit_status;
    }

    return PM_OK;
}

ProgramManagerStatus ProgramManager_DispatchEvent(const PNO_Event *event)
{
    PNO_LoaderStatus loader_status;
    ProgramManagerStatus exit_status;
    int32_t index;

    if (!g_initialized)
        return PM_ERR_NOT_INITIALIZED;

    if (event == NULL)
        return PM_ERR_ARGUMENT;

    index = g_active_index;

    if (index < 0)
        return PM_ERR_CONSOLE_ACTIVE;

    if (g_applications[index].exit_requested)
    {
        exit_status = pm_process_exit_request(index);
        if (exit_status != PM_ERR_SWITCH_BLOCKED)
            return exit_status;
    }

    g_callback_index = index;
    loader_status = PNO_ProgramHandleEvent(&g_applications[index].program, event);
    g_callback_index = -1;

    g_last_loader_status = loader_status;

    if (loader_status != PNO_LOADER_OK)
        return PM_ERR_LOADER;

    if (g_applications[index].exit_requested)
    {
        exit_status = pm_process_exit_request(index);
        if (exit_status != PM_ERR_SWITCH_BLOCKED)
            return exit_status;
    }

    return PM_OK;
}

ProgramManagerStatus ProgramManager_Shutdown(void)
{
    uint32_t i;
    ProgramManagerStatus result = PM_OK;

    if (!g_initialized)
        return PM_OK;

    if (g_active_index >= 0)
    {
        (void)PNO_ProgramDeactivate(&g_applications[g_active_index].program);
        pm_publish_active(-1);
    }

    for (i = 0u; i < g_application_count; ++i)
    {
        if (!g_applications[i].info.loaded)
            continue;

        g_last_loader_status = PNO_Unload(&g_applications[i].program);
        if (g_last_loader_status != PNO_LOADER_OK)
        {
            result = PM_ERR_LOADER;
            continue;
        }

        memset(&g_applications[i].program, 0, sizeof(g_applications[i].program));
        g_applications[i].info.loaded = false;
        g_applications[i].info.active = false;
        if (g_loaded_count != 0u)
            --g_loaded_count;
    }

    if (result == PM_OK)
    {
        g_loaded_count = 0u;
        g_active_index = -1;
        g_program = PROGRAM_CONSOLE;
        g_initialized = false;
    }

    return result;
}

ProgramManagerStatus ProgramManager_RequestExit(void)
{
    if (!g_initialized)
        return PM_ERR_NOT_INITIALIZED;

    if (g_callback_index < 0 || g_callback_index != g_active_index || (uint32_t)g_callback_index >= g_application_count || !g_applications[g_callback_index].info.loaded)
        return PM_ERR_STATE;

    g_applications[g_callback_index].exit_requested = true;
    return PM_OK;
}

ProgramState ProgramManager_GetActive(void)
{
    return g_program;
}

const char *ProgramManager_GetActiveName(void)
{
    return pm_name_for_index(g_active_index);
}

bool ProgramManager_IsConsoleActive(void)
{
    return g_initialized && g_active_index < 0;
}

bool ProgramManager_IsActiveName(const char *object_name)
{
    return g_initialized && g_active_index >= 0 &&
        pm_name_equal(g_applications[g_active_index].info.name, object_name);
}

bool ProgramManager_IsLoaded(const char *object_name)
{
    int32_t index;

    if (!g_initialized || object_name == NULL)
        return false;

    index = pm_find_application(object_name);
    return index >= 0 && g_applications[index].info.loaded;
}

uint32_t ProgramManager_GetDiscoveredCount(void)
{
    return g_initialized ? g_application_count : 0u;
}

uint32_t ProgramManager_GetLoadedCount(void)
{
    return g_initialized ? g_loaded_count : 0u;
}

bool ProgramManager_GetApplicationInfo(uint32_t index, ProgramManagerApplicationInfo *info)
{
    if (!g_initialized || info == NULL || index >= g_application_count)
        return false;

    *info = g_applications[index].info;
    info->active = ((int32_t)index == g_active_index);
    return true;
}

PNO_LoaderStatus ProgramManager_GetLastLoaderStatus(void)
{
    return g_last_loader_status;
}

const char *ProgramManager_StatusString(ProgramManagerStatus status)
{
    static const char *const names[] =
    {
        "OK",
        "invalid argument",
        "not initialized",
        "FAS operation failed",
        "too many PNO applications",
        "application not found",
        "application already loaded",
        "application not loaded",
        "no free application slot",
        "PNO loader failed",
        "invalid manager state",
        "application switch currently blocked",
        "console is active"
    };

    if ((uint32_t)status >= (uint32_t)(sizeof(names) / sizeof(names[0])))
        return "unknown ProgramManager status";

    return names[(uint32_t)status];
}

