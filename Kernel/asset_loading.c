
// asset_loading.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

// TODO: Host-side FAS image writer: A utility on your development machine that creates a FAS object directly in the USB image.

#include "asset_loading.h"
#include "FAS_32.h"
#include "xHCI.h"   // for XHCI_BULK_MAX_TRB_LENGTH

#include <string.h>


#define XHCI_BULK_MULTI_MAX_BYTES (31u * XHCI_BULK_MAX_TRB_LENGTH)  // WARNING: DMA is only 4 MiB!
#define ASSET_LOAD_CHUNK_SIZE XHCI_BULK_MULTI_MAX_BYTES


AssetLoadStatus asset_load_fas_object(
    uint32_t device_id,
    const char *name,
    void *destination,
    size_t capacity,
    uint64_t *loaded_size)
{
    FAS_ObjectInfo info;
    uint8_t *output = (uint8_t *)destination;
    uint64_t offset = 0u;
    FAS_Status status;

    if (loaded_size != NULL)
        *loaded_size = 0u;

    if (name == NULL || destination == NULL || capacity == 0u)
        return ASSET_LOAD_INVALID;

    status = fas_get_info(device_id, name, &info);

    if (status == FAS_ERR_NOT_FOUND)
        return ASSET_LOAD_NOT_FOUND;

    if (status != FAS_OK)
        return ASSET_LOAD_FAS_ERROR;

    if (info.size_bytes == 0u)
        return ASSET_LOAD_INVALID;

    if (info.size_bytes > (uint64_t)capacity)
        return ASSET_LOAD_NO_SPACE;

    while (offset < info.size_bytes)
    {
        uint64_t remaining = info.size_bytes - offset;
        uint64_t chunk = remaining;

        if (chunk > ASSET_LOAD_CHUNK_SIZE)
            chunk = ASSET_LOAD_CHUNK_SIZE;

        status = fas_read(
            device_id,
            info.object_id,
            offset,
            chunk,
            output + (size_t)offset
        );

        if (status != FAS_OK)
            return ASSET_LOAD_READ_ERROR;

        offset += chunk;
    }

    if (loaded_size != NULL)
        *loaded_size = info.size_bytes;

    return ASSET_LOAD_OK;
}

const char *asset_load_status_string(AssetLoadStatus status)
{
    switch (status)
    {
        case ASSET_LOAD_OK:          return "OK";
        case ASSET_LOAD_INVALID:     return "Invalid asset or argument";
        case ASSET_LOAD_FAS_ERROR:   return "FAS unavailable or metadata error";
        case ASSET_LOAD_NOT_FOUND:   return "Asset not found";
        case ASSET_LOAD_NO_SPACE:    return "Destination too small";
        case ASSET_LOAD_READ_ERROR:  return "FAS read failed";
        case ASSET_LOAD_RAW_ERROR:   return "Raw disk read unavailable or failed";
        default:                     return "Unknown asset loading error";
    }
}

// Raw asset loading.
AssetLoadStatus asset_load_raw(uint32_t device_id, uint64_t start_lba, uint64_t size_bytes, void *destination, size_t capacity)
{
    FAS_DeviceInfo info;
    FAS_Status status;
    uint8_t *out = (uint8_t *)destination;
    uint64_t sector_size;
    uint64_t full_sectors;
    uint64_t remaining;
    uint64_t lba;
    uint64_t available;
    size_t tail_bytes;

    if (destination == NULL || size_bytes == 0u || size_bytes > (uint64_t)capacity)
        return ASSET_LOAD_INVALID;

    status = fas_get_device_info(device_id, &info);

    if (status != FAS_OK || !info.present)
        return ASSET_LOAD_RAW_ERROR;

    sector_size = info.sector_size;

    if (sector_size < 512u || sector_size > 4096u || start_lba >= info.sector_count)
        return ASSET_LOAD_INVALID;

    available = info.sector_count - start_lba;
    full_sectors = size_bytes / sector_size;
    tail_bytes = (size_t)(size_bytes % sector_size);

    if (full_sectors > available || (tail_bytes != 0u && full_sectors >= available))
        return ASSET_LOAD_INVALID;

    lba = start_lba;
    remaining = full_sectors;

    while (remaining != 0u)
    {
        uint32_t count = remaining > UINT32_MAX ? UINT32_MAX : (uint32_t)remaining;

        status = fas_device_read_sectors(device_id, lba, count, out);

        if (status != FAS_OK)
            return ASSET_LOAD_READ_ERROR;

        lba += count;
        out += (size_t)count * (size_t)sector_size;
        remaining -= count;
    }

    if (tail_bytes != 0u)
    {
        uint8_t sector_buffer[4096];

        status = fas_device_read_sectors(device_id, lba, 1u, sector_buffer);

        if (status != FAS_OK)
            return ASSET_LOAD_READ_ERROR;

        memcpy(out, sector_buffer, tail_bytes);
    }

    return ASSET_LOAD_OK;
}
