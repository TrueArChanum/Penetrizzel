
// asset_loading.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef ASSET_LOADING_H
#define ASSET_LOADING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum
{
    ASSET_LOAD_OK = 0,
    ASSET_LOAD_INVALID,
    ASSET_LOAD_FAS_ERROR,
    ASSET_LOAD_NOT_FOUND,
    ASSET_LOAD_NO_SPACE,
    ASSET_LOAD_READ_ERROR,
    ASSET_LOAD_RAW_ERROR
} AssetLoadStatus;

AssetLoadStatus asset_load_fas_object(
    uint32_t device_id,
    const char *name,
    void *destination,
    size_t capacity,
    uint64_t *loaded_size
);

const char *asset_load_status_string(AssetLoadStatus status);

AssetLoadStatus asset_load_raw(uint32_t device_id, uint64_t start_lba, uint64_t size_bytes, void *destination, size_t capacity);

#endif
