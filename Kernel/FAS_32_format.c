
// FAS_32_format.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "FAS_32_format.h"

#include <string.h>


uint32_t fas32_crc32(const void *data, size_t length)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFu;
    size_t i;
    unsigned int bit;

    if (data == NULL && length != 0u)
    {
        return 0u;
    }

    for (i = 0u; i < length; ++i)
    {
        crc ^= bytes[i];

        for (bit = 0u; bit < 8u; ++bit)
        {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1u);

            crc = (crc >> 1) ^ (FAS32_CRC32_POLYNOMIAL & mask);
        }
    }

    return ~crc;
}

bool fas32_valid_sector_size(uint32_t sector_size)
{
    if (sector_size < FAS32_MIN_SECTOR_SIZE || sector_size > FAS32_MAX_SECTOR_SIZE)
    {
        return false;
    }

    if ((sector_size & (sector_size - 1u)) != 0u)
    {
        return false;
    }

    return (FAS32_ALLOCATION_BYTES % sector_size) == 0u;
}

bool fas32_valid_name(const char *name)
{
    size_t i;

    if (name == NULL || name[0] == '\0')
        return false;

    for (i = 0u; i < FAS32_NAME_BYTES; ++i)
    {
        unsigned char c = (unsigned char)name[i];

        if (c == '\0')
            return i != 0u;

        if (c < 0x20u || c > 0x7Eu)
            return false;
    }

    return false;
}

bool fas32_validate_object_record(const uint8_t record[FAS32_OBJECT_RECORD_BYTES])
{
    uint32_t object_id;
    uint32_t state;
    uint32_t extent_count;
    uint64_t object_size;
    size_t i;
    bool terminated = false;

    if (record == NULL)
    {
        return false;
    }

    object_id = fas32_get_u32(record + FAS32_OBJECT_ID_OFFSET);

    state = fas32_get_u32(record + FAS32_OBJECT_STATE_OFFSET);

    extent_count = fas32_get_u32(record + FAS32_OBJECT_EXTENT_COUNT_OFFSET);

    object_size = fas32_get_u64(record + FAS32_OBJECT_SIZE_OFFSET);

    if (state > FAS32_OBJECT_DELETED || extent_count > FAS32_MAX_EXTENTS)
    {
        return false;
    }

    if (state == FAS32_OBJECT_FREE)
    {
        return object_id == 0u && extent_count == 0u;
    }

    if (object_id == 0u)
    {
        return false;
    }

    for (i = 0u; i < FAS32_NAME_BYTES; ++i)
    {
        unsigned char c = record[FAS32_OBJECT_NAME_OFFSET + i];

        if (c == '\0')
        {
            terminated = true;
            break;
        }

        if (c < 0x20u || c > 0x7Eu)
        {
            return false;
        }
    }

    if (!terminated || i == 0u)
    {
        return false;
    }

    if (state == FAS32_OBJECT_PREPARED || state == FAS32_OBJECT_VALID)
    {
        if ((object_size == 0u && extent_count != 0u) || (object_size != 0u && extent_count == 0u))
        {
            return false;
        }
    }

    if (state == FAS32_OBJECT_DELETED && extent_count != 0u)
    {
        return false;
    }

    for (i = 0u; i < extent_count; ++i)
    {
        const uint8_t *extent = record + FAS32_OBJECT_EXTENTS_OFFSET + i * FAS32_EXTENT_RECORD_BYTES;

        uint64_t start_unit = fas32_get_u64(extent);
        uint64_t unit_count = fas32_get_u64(extent + 8u);

        if (unit_count == 0u || start_unit > UINT64_MAX - unit_count)
        {
            return false;
        }
    }

    return true;
}

bool fas32_encode_superblock(
    uint8_t *buffer,
    size_t buffer_size,
    const FAS32_SuperblockInfo *info)
{
    uint32_t sector_size;

    if (buffer == NULL || info == NULL)
    {
        return false;
    }

    sector_size = info->sector_size;

    if (!fas32_valid_sector_size(sector_size) || buffer_size < (size_t)sector_size)
    {
        return false;
    }

    if (info->format_major != FAS32_FORMAT_MAJOR || info->format_minor > FAS32_FORMAT_MINOR || info->allocation_bytes != FAS32_ALLOCATION_BYTES ||
        info->flags != 0u || info->region_sector_count < 2u || info->region_start_lba > UINT64_MAX - info->region_sector_count)
    {
        return false;
    }

    memset(buffer, 0, sector_size);

    memcpy(buffer + FAS32_SB_MAGIC_OFFSET, FAS32_MAGIC, FAS32_MAGIC_BYTES);

    fas32_put_u32(buffer + FAS32_SB_MAJOR_OFFSET, info->format_major);

    fas32_put_u32(buffer + FAS32_SB_MINOR_OFFSET, info->format_minor);

    fas32_put_u32(buffer + FAS32_SB_HEADER_BYTES_OFFSET, FAS32_SUPERBLOCK_BYTES);

    fas32_put_u32(buffer + FAS32_SB_SECTOR_SIZE_OFFSET, info->sector_size);

    fas32_put_u32(buffer + FAS32_SB_ALLOCATION_BYTES_OFFSET, info->allocation_bytes);

    fas32_put_u32(buffer + FAS32_SB_FLAGS_OFFSET, info->flags);

    fas32_put_u64(buffer + FAS32_SB_START_LBA_OFFSET, info->region_start_lba);

    fas32_put_u64(buffer + FAS32_SB_SECTOR_COUNT_OFFSET, info->region_sector_count);

    fas32_put_u64(buffer + FAS32_SB_GENERATION_OFFSET, info->generation);

    fas32_put_u32(buffer + FAS32_SB_CRC_OFFSET, fas32_crc32(buffer, FAS32_SUPERBLOCK_BYTES));

    return true;
}

bool fas32_decode_superblock(
    const uint8_t *buffer,
    size_t buffer_size,
    uint32_t expected_sector_size,
    uint64_t expected_start,
    uint64_t expected_count,
    FAS32_SuperblockInfo *info)
{
    uint8_t header[FAS32_SUPERBLOCK_BYTES];
    uint32_t saved_crc;
    uint32_t major;
    uint32_t minor;
    uint32_t sector_size;
    uint32_t allocation_bytes;
    uint64_t stored_start;
    uint64_t stored_count;

    if (buffer == NULL || info == NULL)
    {
        return false;
    }

    if (!fas32_valid_sector_size(expected_sector_size) || buffer_size < (size_t)expected_sector_size)
    {
        return false;
    }

    if (memcmp(buffer + FAS32_SB_MAGIC_OFFSET, FAS32_MAGIC, FAS32_MAGIC_BYTES) != 0)
    {
        return false;
    }

    major = fas32_get_u32(buffer + FAS32_SB_MAJOR_OFFSET);
    minor = fas32_get_u32(buffer + FAS32_SB_MINOR_OFFSET);

    sector_size =
        fas32_get_u32(buffer + FAS32_SB_SECTOR_SIZE_OFFSET);

    allocation_bytes =
        fas32_get_u32(buffer + FAS32_SB_ALLOCATION_BYTES_OFFSET);

    if (major != FAS32_FORMAT_MAJOR || minor > FAS32_FORMAT_MINOR || fas32_get_u32(buffer + FAS32_SB_HEADER_BYTES_OFFSET) != FAS32_SUPERBLOCK_BYTES
        || sector_size != expected_sector_size || !fas32_valid_sector_size(sector_size) || allocation_bytes != FAS32_ALLOCATION_BYTES)
    {
        return false;
    }

    stored_start = fas32_get_u64(buffer + FAS32_SB_START_LBA_OFFSET);

    stored_count = fas32_get_u64(buffer + FAS32_SB_SECTOR_COUNT_OFFSET);

    if (stored_start != expected_start || stored_count != expected_count || stored_count < 2u || stored_start > UINT64_MAX - stored_count)
    {
        return false;
    }

    saved_crc = fas32_get_u32(buffer + FAS32_SB_CRC_OFFSET);

    memcpy(header, buffer, sizeof(header));

    memset(header + FAS32_SB_CRC_OFFSET, 0, FAS32_SB_CRC_BYTES);

    if (saved_crc != fas32_crc32(header, sizeof(header)))
    {
        return false;
    }

    {
        size_t i;

        for (i = FAS32_SUPERBLOCK_BYTES; i < (size_t)sector_size; ++i)
        {
            if (buffer[i] != 0u)
            {
                return false;
            }
        }
    }

    if (fas32_get_u32(buffer + FAS32_SB_FLAGS_OFFSET) != 0u)
    {
        return false;
    }

    info->format_major = major;
    info->format_minor = minor;
    info->sector_size = sector_size;
    info->allocation_bytes = allocation_bytes;

    info->flags = fas32_get_u32(buffer + FAS32_SB_FLAGS_OFFSET);

    info->region_start_lba = stored_start;
    info->region_sector_count = stored_count;

    info->generation = fas32_get_u64(buffer + FAS32_SB_GENERATION_OFFSET);

    return true;
}
