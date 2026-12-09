
// PNO_Loader.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "PNO_Loader.h"

#include <limits.h>
#include <string.h>

#include "FAS_32.h"
#include "heap.h"

static bool pno_loader_range(uint32_t offset, uint32_t length, uint32_t total)
{
    return offset <= total && length <= total - offset;
}

static bool pno_import_available(uint16_t service_id, uint32_t capabilities)
{
    switch (service_id)
    {
        case PNO_SERVICE_MEMORY:        return (capabilities & PNO_CAP_MEMORY) != 0u;
        case PNO_SERVICE_LOG:           return (capabilities & PNO_CAP_LOG) != 0u;
        case PNO_SERVICE_TIME:          return (capabilities & PNO_CAP_TIME) != 0u;
        case PNO_SERVICE_STORAGE:       return (capabilities & (PNO_CAP_STORAGE_READ | PNO_CAP_STORAGE_WRITE)) != 0u;
        case PNO_SERVICE_VIDEO:         return (capabilities & PNO_CAP_VIDEO) != 0u;
        case PNO_SERVICE_AUDIO:         return (capabilities & PNO_CAP_AUDIO) != 0u;
        case PNO_SERVICE_STORAGE_SYNC:  return (capabilities & PNO_CAP_STORAGE_SYNC) != 0u;
        default:                        return false;
    }
}

static PNO_LoaderStatus pno_check_imports(
    const uint8_t *file,
    size_t file_size,
    const PNO_Header *header,
    const KernelServices *services)
{
    uint32_t i;

    if ((header->capabilities_hi != 0u) ||
        ((header->capabilities_lo & ~services->capabilities) != 0u))
        return PNO_LOADER_ERR_CAPABILITY;

    for (i = 0u; i < header->import_count; ++i)
    {
        PNO_Import import_record;
        bool available;
        PNO_Status status;

        status = PNO_DecodeImport(file, file_size, header, i, &import_record);
        if (status != PNO_OK)
            return PNO_LOADER_ERR_FORMAT;

        if (import_record.minimum_version > PNO_SERVICE_VERSION_1)
        {
            if ((import_record.flags & PNO_IMPORT_REQUIRED) != 0u)
                return PNO_LOADER_ERR_IMPORT;
            continue;
        }

        available = pno_import_available(import_record.service_id, services->capabilities);
        if (!available)
        {
            if ((import_record.flags & PNO_IMPORT_REQUIRED) != 0u)
                return PNO_LOADER_ERR_IMPORT;
        }
    }

    return PNO_LOADER_OK;
}

static PNO_LoaderStatus pno_copy_sections(
    const uint8_t *file,
    const PNO_Header *header,
    uint8_t *image)
{
    uint32_t i;

    memset(image, 0, header->image_size);

    for (i = 0u; i < PNO_SECTION_COUNT; ++i)
    {
        const PNO_Section *section = &header->sections[i];

        if (!pno_loader_range(section->file_offset, section->file_size, header->file_size) ||
            !pno_loader_range(section->image_rva, section->memory_size, header->image_size))
            return PNO_LOADER_ERR_FORMAT;

        memcpy(image + section->image_rva, file + section->file_offset, section->file_size);
    }

    if (header->bss_size != 0u)
    {
        if (!pno_loader_range(header->bss_rva, header->bss_size, header->image_size))
            return PNO_LOADER_ERR_FORMAT;
        memset(image + header->bss_rva, 0, header->bss_size);
    }

    return PNO_LOADER_OK;
}

static PNO_LoaderStatus pno_apply_relocations(
    const uint8_t *file,
    size_t file_size,
    const PNO_Header *header,
    uint8_t *image)
{
    uint32_t i;
    uintptr_t base = (uintptr_t)image;

    if (base > UINT32_MAX || header->image_size > UINT32_MAX - (uint32_t)base)
        return PNO_LOADER_ERR_MEMORY;

    for (i = 0u; i < header->relocation_count; ++i)
    {
        PNO_Relocation relocation;
        uint32_t symbol_rva;
        uint32_t value;
        PNO_Status status;

        status = PNO_DecodeRelocation(file, file_size, header, i, &relocation);
        if (status != PNO_OK || relocation.addend < 0)
            return PNO_LOADER_ERR_FORMAT;

        symbol_rva = (uint32_t)relocation.addend;
        if (symbol_rva >= header->image_size ||
            !pno_loader_range(relocation.target_rva, sizeof(uint32_t), header->image_size))
            return PNO_LOADER_ERR_FORMAT;

        if (relocation.type == PNO_RELOC_ABS32)
        {
            value = (uint32_t)base + symbol_rva;
        }
        else if (relocation.type == PNO_RELOC_PC32)
        {
            int64_t displacement = (int64_t)symbol_rva -
            (int64_t)relocation.target_rva;

            if (displacement < INT32_MIN || displacement > INT32_MAX)
                return PNO_LOADER_ERR_FORMAT;

            value = (uint32_t)(int32_t)displacement;
        }
        else
        {
            return PNO_LOADER_ERR_FORMAT;
        }

        PNO_WriteU32(image + relocation.target_rva, value);
    }

    return PNO_LOADER_OK;
}

void PNO_LoaderDefaultLimits(PNO_ValidationLimits *limits)
{
    if (limits == NULL)
        return;

    limits->max_file_size = PNO_LOADER_DEFAULT_MAX_FILE_SIZE;
    limits->max_image_size = PNO_LOADER_DEFAULT_MAX_IMAGE_SIZE;
    limits->max_stack_size = 0u;
    limits->max_arena_size = 0u;
    limits->supported_abi_major = PNO_ABI_VERSION_MAJOR;
    limits->supported_abi_minor = PNO_ABI_VERSION_MINOR;
}

PNO_LoaderStatus PNO_LoadFromFAS(
    uint32_t device_id,
    const char *object_name,
    const KernelServices *services,
    const PNO_ValidationLimits *limits,
    PNO_LoadedProgram *loaded)
{
    FAS_ObjectInfo object_info;
    PNO_ValidationLimits default_limits;
    PNO_Header header;
    PNO_LoaderStatus loader_status;
    PNO_Status format_status;
    PNO_ABI_Status abi_status;
    uint8_t *file = NULL;
    uint8_t *image = NULL;
    size_t file_size;
    int32_t entry_status;
    int32_t init_status;
    FAS_Status fas_status;

    if (object_name == NULL || services == NULL || loaded == NULL)
        return PNO_LOADER_ERR_ARGUMENT;

    memset(loaded, 0, sizeof(*loaded));

    if (PNO_ABI_ValidateServices(services) != PNO_ABI_OK)
        return PNO_LOADER_ERR_ARGUMENT;

    if (limits == NULL)
    {
        PNO_LoaderDefaultLimits(&default_limits);
        limits = &default_limits;
    }

    fas_status = fas_get_info(device_id, object_name, &object_info);
    if (fas_status != FAS_OK)
        return fas_status == FAS_ERR_NOT_FOUND ? PNO_LOADER_ERR_NOT_FOUND : PNO_LOADER_ERR_FAS;

    if (object_info.size_bytes < PNO_HEADER_BYTES ||
        object_info.size_bytes > SIZE_MAX ||
        (limits->max_file_size != 0u && object_info.size_bytes > limits->max_file_size))
        return PNO_LOADER_ERR_FORMAT;

    file_size = (size_t)object_info.size_bytes;
    file = (uint8_t *)mem_alloc(file_size, 16u);
    if (file == NULL)
        return PNO_LOADER_ERR_MEMORY;

    fas_status = fas_read(device_id, object_info.object_id, 0u, object_info.size_bytes, file);
    if (fas_status != FAS_OK)
    {
        mem_free(file);
        return PNO_LOADER_ERR_FAS;
    }

    format_status = PNO_ValidateFile(file, file_size, limits, &header);
    if (format_status != PNO_OK)
    {
        mem_free(file);
        return PNO_LOADER_ERR_FORMAT;
    }

    if (header.stack_size != 0u || header.arena_size != 0u)
    {
        mem_free(file);
        return PNO_LOADER_ERR_UNSUPPORTED_RESOURCE;
    }

    loader_status = pno_check_imports(file, file_size, &header, services);
    if (loader_status != PNO_LOADER_OK)
    {
        mem_free(file);
        return loader_status;
    }

    image = (uint8_t *)mem_alloc(header.image_size, 16u);
    if (image == NULL)
    {
        mem_free(file);
        return PNO_LOADER_ERR_MEMORY;
    }

    loader_status = pno_copy_sections(file, &header, image);
    if (loader_status == PNO_LOADER_OK)
        loader_status = pno_apply_relocations(file, file_size, &header, image);

    mem_free(file);
    file = NULL;

    if (loader_status != PNO_LOADER_OK)
    {
        mem_free(image);
        return loader_status;
    }

    memset(&loaded->program_api, 0, sizeof(loaded->program_api));

    loaded->image = image;
    loaded->image_size = header.image_size;
    loaded->entry = (PNO_EntryFn)(uintptr_t)(image + header.entry_rva);

    entry_status = loaded->entry(services, &loaded->program_api);

    loaded->entry_called = true;

    if (entry_status != 0)
    {
        mem_free(image);
        memset(loaded, 0, sizeof(*loaded));
        return PNO_LOADER_ERR_ENTRY;
    }

    abi_status = PNO_ABI_ValidateProgramAPI(&loaded->program_api);
    if (abi_status != PNO_ABI_OK)
    {
        mem_free(image);
        memset(loaded, 0, sizeof(*loaded));
        return PNO_LOADER_ERR_PROGRAM_API;
    }

    init_status = loaded->program_api.init(
        services,
        &loaded->program_state);

    if (init_status != 0)
    {
        if (loaded->program_state != NULL)
            loaded->program_api.shutdown(loaded->program_state);

        mem_free(image);
        memset(loaded, 0, sizeof(*loaded));

        return PNO_LOADER_ERR_PROGRAM_INIT;
    }

    loaded->initialized = true;
    return PNO_LOADER_OK;
}

PNO_LoaderStatus PNO_ProgramUpdate(PNO_LoadedProgram *loaded, uint32_t delta_ticks)
{
    if (loaded == NULL || !loaded->initialized || loaded->image == NULL)
        return PNO_LOADER_ERR_STATE;

    loaded->program_api.update(loaded->program_state, delta_ticks);
    return PNO_LOADER_OK;
}

PNO_LoaderStatus PNO_ProgramHandleEvent(PNO_LoadedProgram *loaded, const PNO_Event *event)
{
    if (loaded == NULL || event == NULL || !loaded->initialized || loaded->image == NULL)
        return PNO_LOADER_ERR_STATE;

    if (loaded->program_api.handle_event != NULL)
        loaded->program_api.handle_event(loaded->program_state, event);

    return PNO_LOADER_OK;
}

PNO_LoaderStatus PNO_ProgramActivate(PNO_LoadedProgram *loaded)
{
    if (loaded == NULL || !loaded->initialized || loaded->image == NULL)
        return PNO_LOADER_ERR_STATE;

    if (!loaded->active && loaded->program_api.on_activate != NULL)
        loaded->program_api.on_activate(loaded->program_state);

    loaded->active = true;
    return PNO_LOADER_OK;
}

PNO_LoaderStatus PNO_ProgramDeactivate(PNO_LoadedProgram *loaded)
{
    if (loaded == NULL || !loaded->initialized || loaded->image == NULL)
        return PNO_LOADER_ERR_STATE;

    if (loaded->active && loaded->program_api.on_deactivate != NULL)
        loaded->program_api.on_deactivate(loaded->program_state);

    loaded->active = false;
    return PNO_LOADER_OK;
}

PNO_LoaderStatus PNO_Unload(PNO_LoadedProgram *loaded)
{
    bool free_ok;

    if (loaded == NULL)
        return PNO_LOADER_ERR_ARGUMENT;

    if (loaded->image == NULL)
    {
        memset(loaded, 0, sizeof(*loaded));
        return PNO_LOADER_OK;
    }

    if (loaded->initialized)
    {
        if (loaded->active)
            (void)PNO_ProgramDeactivate(loaded);

        loaded->program_api.shutdown(loaded->program_state);
        loaded->initialized = false;
    }

    free_ok = mem_free(loaded->image);
    if (!free_ok)
        return PNO_LOADER_ERR_MEMORY;

    memset(loaded, 0, sizeof(*loaded));
    return PNO_LOADER_OK;
}

const char *PNO_LoaderStatusString(PNO_LoaderStatus status)
{
    static const char *const names[] =
    {
        "OK",
        "invalid argument",
        "subsystem not initialized",
        "FAS object not found",
        "FAS I/O failure",
        "out of memory",
        "invalid PNO file",
        "required capability unavailable",
        "required import unavailable",
        "unsupported stack or arena request",
        "PNO entry point failed",
        "invalid program API",
        "program initialization failed",
        "invalid loaded-program state"
    };

    if ((uint32_t)status >= (uint32_t)(sizeof(names) / sizeof(names[0])))
        return "unknown PNO loader status";

    return names[(uint32_t)status];
}
