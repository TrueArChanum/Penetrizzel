
// FAS_32.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "FAS_32.h"
#include "FAS_32_format.h"
#include "kprintf.h"
#include "pool.h"

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#define FAS_SB_GENERATION   1ull

#define FAS_CATALOG_LBA (FAS32_JOURNAL_LBA + FAS32_JOURNAL_SECTORS)

#define FAS_MAX_TRANSFER_SECTORS    4096u  // Maximum 4096 sectors per FAS batch; FAS batch limit 2 MiB with 512-byte sectors.


typedef enum
{
    FAS_OBJECT_FREE = 0,
    FAS_OBJECT_PREPARED,
    FAS_OBJECT_VALID,
    FAS_OBJECT_DELETED

} FAS_ObjectState;

typedef struct
{
    uint64_t start_unit;
    uint64_t unit_count;

} FAS_Extent;

typedef struct
{
    bool registered;
    bool mounted;

    FAS_BlockDevice block;

    uint64_t region_start_lba;
    uint64_t region_sector_count;

    uint32_t flags;
    uint64_t generation;

    // Cached catalog
    uint8_t *catalog_cache;
    bool catalog_cache_valid;

} FAS_DeviceSlot;


static FAS_DeviceSlot fas_devices[FAS_MAX_DEVICES];

static bool fas_initialized;

static FAS_DeviceSlot *fas_get_slot(uint32_t device_id)
{
    if (!fas_initialized)
    {
        return NULL;
    }

    if (device_id >= FAS_MAX_DEVICES)
    {
        return NULL;
    }

    if (!fas_devices[device_id].registered)
    {
        return NULL;
    }

    return &fas_devices[device_id];
}

static bool fas_valid_range(
    uint64_t offset,
    uint64_t length,
    uint64_t capacity
)
{
    if (offset > capacity)
    {
        return false;
    }

    if (length > (capacity - offset))
    {
        return false;
    }

    return true;
}

static void *fas_alloc_buffer(size_t size)
{
    return size != 0u ? pool_alloc(size) : NULL;
}

static void fas_free_buffer(void *ptr)
{
    if (ptr != NULL && !pool_free(ptr))
        kprintf("FAS: temporary buffer free failed\n");
}

static FAS_Status fas_block_read(FAS_DeviceSlot *slot, uint64_t lba, uint32_t count, void *buffer)
{
    uint8_t *p;
    uint32_t remaining;

    if (slot == NULL || !slot->registered)                                  return FAS_ERR_NO_DEVICE;
    if (slot->block.read == NULL)                                           return FAS_ERR_UNSUPPORTED;
    if (buffer == NULL || count == 0u)                                      return FAS_ERR_INVALID;
    if (!fas_valid_range(lba, (uint64_t)count, slot->block.sector_count))   return FAS_ERR_INVALID;
    if (FAS_MAX_TRANSFER_SECTORS == 0u || slot->block.sector_size == 0u)    return FAS_ERR_INVALID;
    if ((uint64_t)count * slot->block.sector_size > SIZE_MAX)               return FAS_ERR_INVALID;

    p = (uint8_t *)buffer;
    remaining = count;

    while (remaining != 0u)
    {
        uint32_t batch = remaining;
        FAS_Status status;

        if (batch > FAS_MAX_TRANSFER_SECTORS)
            batch = FAS_MAX_TRANSFER_SECTORS;

        status = slot->block.read(slot->block.context, lba, batch, p);

        if (status != FAS_OK)   return status;

        lba += batch;
        remaining -= batch;
        p += (size_t)batch * slot->block.sector_size;
    }
    return FAS_OK;
}

/* NOTE: Intentionally uses single-sector writes for compatibility with block drivers that do not support multi-sector requests.
 *       USB MSC WRITE currently has a 128-sector limit and does not internally split requests.
 *       Can be upgraded to batched writes once the underlying drivers support multi-sector transfers.
*/
static FAS_Status fas_block_write(FAS_DeviceSlot *slot, uint64_t lba, uint32_t count, const void *buffer)
{
    const uint8_t *p = (const uint8_t *)buffer;
    uint32_t i;
    FAS_Status status;

    if (slot == NULL || !slot->registered)                                  return FAS_ERR_NO_DEVICE;
    if (!slot->block.writable)                                              return FAS_ERR_READ_ONLY;
    if (slot->block.write == NULL)                                          return FAS_ERR_UNSUPPORTED;
    if (buffer == NULL || count == 0u)                                      return FAS_ERR_INVALID;
    if (!fas_valid_range(lba, (uint64_t)count, slot->block.sector_count))   return FAS_ERR_INVALID;
    if (slot->block.sector_size == 0u)                                      return FAS_ERR_INVALID;
    if ((uint64_t)count * slot->block.sector_size > SIZE_MAX)               return FAS_ERR_INVALID;

    for (i = 0u; i < count; ++i)
    {
        status = slot->block.write(slot->block.context, lba + i, 1u, p);

        if (status != FAS_OK)
            return status;

        p += slot->block.sector_size;
    }

    return FAS_OK;
}

FAS_Status fas_device_read_sectors(
    uint32_t device_id,
    uint64_t lba,
    uint32_t count,
    void *buffer
)
{
    FAS_DeviceSlot *slot = fas_get_slot(device_id);

    if (slot == NULL)
    {
        return FAS_ERR_NO_DEVICE;
    }

    return fas_block_read(slot, lba, count, buffer);
}

FAS_Status fas_device_flush(
    uint32_t device_id
)
{
    FAS_DeviceSlot *slot = fas_get_slot(device_id);

    if (slot == NULL)
    {
        return FAS_ERR_NO_DEVICE;
    }

    if (slot->block.flush == NULL)
    {
        return FAS_ERR_UNSUPPORTED;
    }

    return slot->block.flush(slot->block.context);
}

static bool fas_make_superblock(
    const FAS_DeviceSlot *slot,
    uint8_t *buffer
)
{
    FAS32_SuperblockInfo info = {0};

    info.format_major = FAS32_FORMAT_MAJOR;
    info.format_minor = FAS32_FORMAT_MINOR;
    info.sector_size = slot->block.sector_size;
    info.allocation_bytes = FAS32_ALLOCATION_BYTES;
    info.region_start_lba = slot->region_start_lba;
    info.region_sector_count = slot->region_sector_count;
    info.generation = slot->generation;

    return fas32_encode_superblock(
        buffer,
        slot->block.sector_size,
        &info
    );
}

static bool fas_validate_superblock(
    const FAS_DeviceSlot *slot,
    const uint8_t *buffer,
    uint64_t expected_start,
    uint64_t expected_count,
    uint64_t *generation
)
{
    FAS32_SuperblockInfo info;

    if (slot == NULL || buffer == NULL || generation == NULL)
    {
        return false;
    }

    if (!fas32_decode_superblock(
            buffer,
            slot->block.sector_size,
            slot->block.sector_size,
            expected_start,
            expected_count,
            &info))
    {
        return false;
    }

    *generation = info.generation;

    return true;
}

static uint32_t fas_catalog_sectors(const FAS_DeviceSlot *slot)
{
    uint64_t bytes = (uint64_t)FAS32_CATALOG_ENTRIES * FAS32_OBJECT_RECORD_BYTES;
    return (uint32_t)((bytes + slot->block.sector_size - 1u) / slot->block.sector_size);
}

static uint64_t fas_data_first_unit(const FAS_DeviceSlot *slot)
{
    uint64_t metadata_sectors;
    uint64_t metadata_bytes;

    if (slot == NULL ||
        slot->block.sector_size == 0u)
    {
        return 0u;
    }

    metadata_sectors =
        (uint64_t)FAS_CATALOG_LBA +
        fas_catalog_sectors(slot);

    if (metadata_sectors >
        UINT64_MAX / slot->block.sector_size)
    {
        return UINT64_MAX;
    }

    metadata_bytes =
        metadata_sectors * slot->block.sector_size;

    if (metadata_bytes >
        UINT64_MAX - (FAS_ALLOCATION_UNIT - 1u))
    {
        return UINT64_MAX;
    }

    return (metadata_bytes + FAS_ALLOCATION_UNIT - 1u) /
           FAS_ALLOCATION_UNIT;
}

static uint64_t fas_data_unit_count(const FAS_DeviceSlot *slot)
{
    uint64_t usable_bytes;
    uint64_t first_unit;

    if (slot == NULL ||
        slot->block.sector_size == 0u ||
        slot->region_sector_count < 2u)
    {
        return 0u;
    }

    usable_bytes =
        (slot->region_sector_count - 1u) *
        (uint64_t)slot->block.sector_size;

    first_unit = fas_data_first_unit(slot);

    if (first_unit == UINT64_MAX ||
        first_unit > usable_bytes / FAS_ALLOCATION_UNIT)
    {
        return 0u;
    }

    return usable_bytes / FAS_ALLOCATION_UNIT - first_unit;
}

static FAS_Status fas_validate_catalog_records(
    const FAS_DeviceSlot *slot,
    const uint8_t *catalog)
{
    uint64_t total_units;
    uint32_t i;
    uint32_t j;

    if (slot == NULL || catalog == NULL)
        return FAS_ERR_INVALID;

    total_units = fas_data_unit_count(slot);

    for (i = 0u; i < FAS32_CATALOG_ENTRIES; ++i)
    {
        const uint8_t *r =
            catalog + (size_t)i * FAS32_OBJECT_RECORD_BYTES;

        uint32_t state =
            fas32_get_u32(r + FAS32_OBJECT_STATE_OFFSET);

        uint32_t id;
        uint32_t extent_count;
        uint64_t size;
        uint64_t expected_units;
        uint64_t start;
        uint64_t count;

        if (state == FAS32_OBJECT_FREE)
            continue;

        if (state != FAS32_OBJECT_VALID &&
            state != FAS32_OBJECT_PREPARED)
        {
            return FAS_ERR_CORRUPT;
        }

        if (!fas32_validate_object_record(r))
            return FAS_ERR_CORRUPT;

        id = fas32_get_u32(r + FAS32_OBJECT_ID_OFFSET);
        size = fas32_get_u64(r + FAS32_OBJECT_SIZE_OFFSET);
        extent_count =
            fas32_get_u32(r + FAS32_OBJECT_EXTENT_COUNT_OFFSET);

        if (id == 0u || size == 0u || size > UINT64_MAX - (FAS_ALLOCATION_UNIT - 1u))
        {
            return FAS_ERR_CORRUPT;
        }

        expected_units =
            (size + FAS_ALLOCATION_UNIT - 1u) /
            FAS_ALLOCATION_UNIT;

        if (extent_count != 1u)
            return FAS_ERR_CORRUPT;

        start = fas32_get_u64(
            r + FAS32_OBJECT_EXTENTS_OFFSET);

        count = fas32_get_u64(
            r + FAS32_OBJECT_EXTENTS_OFFSET + 8u);

        if (count != expected_units ||
            start >= total_units ||
            count == 0u ||
            count > total_units - start)
        {
            return FAS_ERR_CORRUPT;
        }

        for (j = 0u; j < i; ++j)
        {
            const uint8_t *other =
                catalog + (size_t)j * FAS32_OBJECT_RECORD_BYTES;

            uint32_t other_state =
                fas32_get_u32(
                    other + FAS32_OBJECT_STATE_OFFSET);

            if (other_state != FAS32_OBJECT_VALID &&
                other_state != FAS32_OBJECT_PREPARED)
            {
                continue;
            }

            if (fas32_get_u32(
                    other + FAS32_OBJECT_ID_OFFSET) == id)
            {
                return FAS_ERR_CORRUPT;
            }

            if (memcmp(
                    other + FAS32_OBJECT_NAME_OFFSET,
                    r + FAS32_OBJECT_NAME_OFFSET,
                    FAS_NAME_MAX + 1u) == 0)
            {
                return FAS_ERR_CORRUPT;
            }
        }
    }

    for (i = 0u; i < FAS32_CATALOG_ENTRIES; ++i)
    {
        const uint8_t *r =
            catalog + (size_t)i * FAS32_OBJECT_RECORD_BYTES;

        uint32_t state =
            fas32_get_u32(r + FAS32_OBJECT_STATE_OFFSET);

        uint64_t start;
        uint64_t count;

        if (state != FAS32_OBJECT_VALID &&
            state != FAS32_OBJECT_PREPARED)
        {
            continue;
        }

        start = fas32_get_u64(
            r + FAS32_OBJECT_EXTENTS_OFFSET);

        count = fas32_get_u64(
            r + FAS32_OBJECT_EXTENTS_OFFSET + 8u);

        for (j = i + 1u; j < FAS32_CATALOG_ENTRIES; ++j)
        {
            const uint8_t *other =
                catalog + (size_t)j * FAS32_OBJECT_RECORD_BYTES;

            uint32_t other_state =
                fas32_get_u32(
                    other + FAS32_OBJECT_STATE_OFFSET);

            uint64_t other_start;
            uint64_t other_count;

            if (other_state != FAS32_OBJECT_VALID &&
                other_state != FAS32_OBJECT_PREPARED)
            {
                continue;
            }

            other_start = fas32_get_u64(
                other + FAS32_OBJECT_EXTENTS_OFFSET);

            other_count = fas32_get_u64(
                other + FAS32_OBJECT_EXTENTS_OFFSET + 8u);

            if (start < other_start + other_count &&
                other_start < start + count)
            {
                return FAS_ERR_CORRUPT;
            }
        }
    }

    return FAS_OK;
}

static bool fas_extent_overlaps(
    const uint8_t *catalog,
    uint64_t start,
    uint64_t count)
{
    uint32_t i;

    for (i = 0u; i < FAS32_CATALOG_ENTRIES; ++i)
    {
        const uint8_t *r =
            catalog + (size_t)i * FAS32_OBJECT_RECORD_BYTES;

        uint32_t state =
            fas32_get_u32(r + FAS32_OBJECT_STATE_OFFSET);

        uint64_t es;
        uint64_t ec;

        if (state != FAS32_OBJECT_VALID &&
            state != FAS32_OBJECT_PREPARED)
        {
            continue;
        }

        es = fas32_get_u64(
            r + FAS32_OBJECT_EXTENTS_OFFSET);

        ec = fas32_get_u64(
            r + FAS32_OBJECT_EXTENTS_OFFSET + 8u);

        if (start < es + ec && es < start + count)
            return true;
    }

    return false;
}

static FAS_Status fas_find_free_units(
    FAS_DeviceSlot *slot,
    const uint8_t *catalog,
    uint64_t count,
    uint64_t *start)
{
    uint64_t total;
    uint64_t candidate;

    if (slot == NULL || catalog == NULL || start == NULL ||
        count == 0u)
    {
        return FAS_ERR_INVALID;
    }

    total = fas_data_unit_count(slot);

    if (count > total)
        return FAS_ERR_NO_SPACE;

    for (candidate = 0u;
         candidate <= total - count;
         ++candidate)
    {
        if (!fas_extent_overlaps(catalog, candidate, count)) // TODO: O(total allocation units * catalog entries)
        {
            *start = candidate;
            return FAS_OK;
        }
    }

    return FAS_ERR_NO_SPACE;
}

static FAS_Status fas_catalog_load(FAS_DeviceSlot *slot, uint8_t **out)
{
    uint32_t sectors;
    uint64_t bytes;
    uint8_t *buffer;
    FAS_Status status;

    if (out == NULL)
        return FAS_ERR_INVALID;

    *out = NULL;

    if (slot == NULL || !slot->mounted)
        return FAS_ERR_NOT_MOUNTED;

    sectors = fas_catalog_sectors(slot);

    if (sectors == 0u || slot->block.sector_size == 0u)
        return FAS_ERR_CORRUPT;

    bytes = (uint64_t)sectors * slot->block.sector_size;

    if (bytes > SIZE_MAX)
        return FAS_ERR_NO_SPACE;

    if (slot->region_sector_count < 2u || (uint64_t)FAS_CATALOG_LBA + sectors > slot->region_sector_count - 1u) return FAS_ERR_NO_SPACE;

    buffer = (uint8_t *)fas_alloc_buffer((size_t)bytes);

    if (buffer == NULL)
        return FAS_ERR_NO_SPACE;

    status = fas_block_read(slot, slot->region_start_lba + FAS_CATALOG_LBA, sectors, buffer);

    if (status != FAS_OK)
    {
        fas_free_buffer(buffer);
        return status;
    }

    *out = buffer;
    return FAS_OK;
}

//BEGIN Cached catalog
static void fas_catalog_cache_invalidate(FAS_DeviceSlot *slot)
{
    if (slot == NULL)
        return;

    if (slot->catalog_cache != NULL)
    {
        fas_free_buffer(slot->catalog_cache);
        slot->catalog_cache = NULL;
    }

    slot->catalog_cache_valid = false;
}

static FAS_Status fas_catalog_cache_get(
    FAS_DeviceSlot *slot,
    uint8_t **catalog
)
{
    FAS_Status status;
    uint8_t *loaded;

    if (catalog != NULL)
        *catalog = NULL;

    if (slot == NULL || catalog == NULL || !slot->registered)
        return FAS_ERR_INVALID;

    if (!slot->mounted)
        return FAS_ERR_NOT_MOUNTED;

    // Fast path: already cached.
    if (slot->catalog_cache_valid &&
        slot->catalog_cache != NULL)
    {
        *catalog = slot->catalog_cache;
        return FAS_OK;
    }

    // Discard any incomplete or invalid previous cache.
    fas_catalog_cache_invalidate(slot);

    status = fas_catalog_load(slot, &loaded);

    if (status != FAS_OK)
        return status;

    if (loaded == NULL)
        return FAS_ERR_CORRUPT;

    status = fas_validate_catalog_records(slot, loaded);

    if (status != FAS_OK)
    {
        fas_free_buffer(loaded);
        return status;
    }

    slot->catalog_cache = loaded;
    slot->catalog_cache_valid = true;

    *catalog = slot->catalog_cache;

    return FAS_OK;
}

FAS_Status fas_device_write_sectors(
    uint32_t device_id,
    uint64_t lba,
    uint32_t count,
    const void *buffer
)
{
    FAS_DeviceSlot *slot = fas_get_slot(device_id);
    uint64_t catalog_start;
    uint64_t catalog_end;
    uint64_t write_end;
    uint32_t catalog_sectors;
    FAS_Status status;

    if (slot == NULL)
        return FAS_ERR_NO_DEVICE;

    if (!slot->block.writable)
        return FAS_ERR_READ_ONLY;

    if (buffer == NULL || count == 0u)
        return FAS_ERR_INVALID;

    if (!fas_valid_range(lba, count, slot->block.sector_count))
        return FAS_ERR_INVALID;

    if (slot->mounted)
    {
        catalog_sectors = fas_catalog_sectors(slot);
        catalog_start = slot->region_start_lba + FAS_CATALOG_LBA;
        catalog_end = catalog_start + catalog_sectors;
        write_end = lba + count;

        if (lba < catalog_end && catalog_start < write_end)
            fas_catalog_cache_invalidate(slot);
    }

    status = fas_block_write(slot, lba, count, buffer);

    return status;
}
//END Cached catalog

static FAS_Status fas_catalog_store(FAS_DeviceSlot *slot, const uint8_t *catalog)
{
    uint32_t sectors;
    FAS_Status status;

    if (slot == NULL || catalog == NULL)  return FAS_ERR_INVALID;
    if (!slot->block.writable)            return FAS_ERR_READ_ONLY;

    sectors = fas_catalog_sectors(slot);

    status = fas_block_write(slot, slot->region_start_lba + FAS_CATALOG_LBA, sectors, catalog);

    fas_catalog_cache_invalidate(slot);

    if (status != FAS_OK)
        return status;

    if (slot->block.flush != NULL)
        return slot->block.flush(slot->block.context);

    return FAS_OK;
}

static uint8_t *fas_catalog_record(uint8_t *catalog, uint32_t index)
{
    return catalog + (size_t)index * FAS32_OBJECT_RECORD_BYTES;
}

static bool fas_record_name_equal(const uint8_t *record, const char *name)
{
    return memcmp(record + FAS32_OBJECT_NAME_OFFSET, name, strlen(name) + 1u) == 0;
}

static int32_t fas_catalog_find_name(const uint8_t *catalog, const char *name)
{
    uint32_t i;

    for (i = 0u; i < FAS32_CATALOG_ENTRIES; ++i)
    {
        const uint8_t *r = catalog + (size_t)i * FAS32_OBJECT_RECORD_BYTES;
        uint32_t state = fas32_get_u32(r + FAS32_OBJECT_STATE_OFFSET);

        if ((state == FAS32_OBJECT_VALID || state == FAS32_OBJECT_PREPARED) &&
            fas_record_name_equal(r, name))
            return (int32_t)i;
    }

    return -1;
}

static int32_t fas_catalog_find_id(const uint8_t *catalog, uint32_t object_id)
{
    uint32_t i;

    for (i = 0u; i < FAS32_CATALOG_ENTRIES; ++i)
    {
        const uint8_t *r = catalog + (size_t)i * FAS32_OBJECT_RECORD_BYTES;
        uint32_t state = fas32_get_u32(r + FAS32_OBJECT_STATE_OFFSET);

        if ((state == FAS32_OBJECT_VALID || state == FAS32_OBJECT_PREPARED) &&
            fas32_get_u32(r + FAS32_OBJECT_ID_OFFSET) == object_id)
            return (int32_t)i;
    }

    return -1;
}

static FAS_Status fas_transfer_object(
    FAS_DeviceSlot *slot,
    const uint8_t *record,
    uint64_t offset,
    uint64_t length,
    void *buffer,
    bool write,
    bool flush_after_write)
{
    uint64_t size;
    uint64_t unit;
    uint64_t units;
    uint64_t total_units;
    uint64_t first_unit;
    uint64_t object_bytes;
    uint64_t absolute;
    uint64_t remaining;
    uint64_t region_bytes;

    uint8_t *p;
    uint8_t *sector = NULL;

    uint32_t ss;
    FAS_Status status = FAS_OK;

    if (slot == NULL || record == NULL)
        return FAS_ERR_INVALID;

    if (!slot->mounted)
        return FAS_ERR_NOT_MOUNTED;

    if (write && !slot->block.writable)
        return FAS_ERR_READ_ONLY;

    ss = slot->block.sector_size;

    if (ss == 0u || slot->region_sector_count < 2u)
        return FAS_ERR_CORRUPT;

    if (length > SIZE_MAX)
        return FAS_ERR_INVALID;

    size = fas32_get_u64(
        record + FAS32_OBJECT_SIZE_OFFSET);

    if (offset > size || length > size - offset)
        return FAS_ERR_INVALID;

    if (length == 0u)
        return FAS_OK;

    if (buffer == NULL)
        return FAS_ERR_INVALID;

    if (fas32_get_u32(record + FAS32_OBJECT_EXTENT_COUNT_OFFSET) != 1u)
        return FAS_ERR_CORRUPT;

    unit = fas32_get_u64(record + FAS32_OBJECT_EXTENTS_OFFSET);

    units = fas32_get_u64(record + FAS32_OBJECT_EXTENTS_OFFSET + 8u);

    total_units = fas_data_unit_count(slot);
    first_unit = fas_data_first_unit(slot);

    if (first_unit == UINT64_MAX || unit >= total_units || units == 0u || units > total_units - unit || unit > UINT64_MAX - first_unit)
    {
        return FAS_ERR_CORRUPT;
    }

    if (units > UINT64_MAX / FAS_ALLOCATION_UNIT)
        return FAS_ERR_CORRUPT;

    object_bytes = units * (uint64_t)FAS_ALLOCATION_UNIT;

    if (size > object_bytes)
        return FAS_ERR_CORRUPT;

    if (first_unit + unit > UINT64_MAX / FAS_ALLOCATION_UNIT)
    {
        return FAS_ERR_CORRUPT;
    }

    absolute = (first_unit + unit) * (uint64_t)FAS_ALLOCATION_UNIT;

    if (absolute > UINT64_MAX - offset)
        return FAS_ERR_CORRUPT;

    absolute += offset;

    if (slot->region_sector_count - 1u > UINT64_MAX / ss)
    {
        return FAS_ERR_CORRUPT;
    }

    region_bytes = (slot->region_sector_count - 1u) * (uint64_t)ss;

    if (absolute >= region_bytes || length > region_bytes - absolute)
    {
        return FAS_ERR_CORRUPT;
    }

    remaining = length;
    p = (uint8_t *)buffer;

    while (remaining != 0u)
    {
        uint64_t lba_offset;
        uint64_t physical_lba;
        uint64_t full_sectors;
        uint64_t bytes;
        uint32_t in_sector;
        uint32_t batch;

        lba_offset = absolute / ss;
        in_sector = (uint32_t)(absolute % ss);

        if (lba_offset >= slot->region_sector_count - 1u)
        {
            status = FAS_ERR_CORRUPT;
            break;
        }

        if (slot->region_start_lba > UINT64_MAX - lba_offset)
        {
            status = FAS_ERR_CORRUPT;
            break;
        }

        physical_lba = slot->region_start_lba + lba_offset;

        if (in_sector != 0u || remaining < ss)
        {
            uint32_t chunk = ss - in_sector;

            if ((uint64_t)chunk > remaining)
                chunk = (uint32_t)remaining;

            if (sector == NULL)
            {
                sector = (uint8_t *)fas_alloc_buffer(ss);

                if (sector == NULL)
                {
                    status = FAS_ERR_NO_SPACE;
                    break;
                }
            }

            status = fas_block_read(
                slot,
                physical_lba,
                1u,
                sector
            );

            if (status != FAS_OK)
                break;

            if (write)
            {
                memcpy(sector + in_sector, p, chunk);

                status = fas_block_write(
                    slot,
                    physical_lba,
                    1u,
                    sector
                );

                if (status != FAS_OK)
                    break;
            }
            else
            {
                memcpy(p, sector + in_sector, chunk);
            }

            absolute += chunk;
            p += chunk;
            remaining -= chunk;

            continue;
        }

        full_sectors = remaining / ss;

        batch = (full_sectors > FAS_MAX_TRANSFER_SECTORS)
            ? FAS_MAX_TRANSFER_SECTORS
            : (uint32_t)full_sectors;

        if (batch == 0u)
        {
            status = FAS_ERR_CORRUPT;
            break;
        }

        if (write)
        {
            status = fas_block_write(
                slot,
                physical_lba,
                batch,
                p
            );
        }
        else
        {
            status = fas_block_read(
                slot,
                physical_lba,
                batch,
                p
            );
        }

        if (status != FAS_OK)
            break;

        bytes = (uint64_t)batch * ss;

        absolute += bytes;
        p += (size_t)bytes;
        remaining -= bytes;
    }


    if (status == FAS_OK && write && flush_after_write && slot->block.flush != NULL)
    {
        status = slot->block.flush(slot->block.context);
    }

    fas_free_buffer(sector);

    return status;
}

FAS_Status fas_init(void)
{
    uint32_t i;

    if (fas_initialized)
    {

        //TODO The first registered device becomes ID 0. This is fragile.
        for (i = 0u; i < FAS_MAX_DEVICES; ++i)
        {
            if (fas_devices[i].registered)
            {
                return FAS_ERR_BUSY;
            }
        }

        return FAS_OK;
    }

    memset(fas_devices, 0, sizeof(fas_devices));
    fas_initialized = true;

    return FAS_OK;
}

FAS_Status fas_register_device(
    const FAS_BlockDevice *device,
    uint32_t *device_id
)
{
    uint32_t i;
    uint64_t capacity_bytes;
    FAS_DeviceSlot *slot;

    if (!fas_initialized)
    {
        return FAS_ERR_NOT_READY;
    }

    if (device == NULL || device_id == NULL)
    {
        return FAS_ERR_INVALID;
    }

    *device_id = FAS_DEVICE_ID_INVALID;

    if (device->read == NULL)
    {
        return FAS_ERR_INVALID;
    }

    if (!fas32_valid_sector_size(device->sector_size))
    {
        return FAS_ERR_UNSUPPORTED;
    }

    if (device->sector_count == 0u)
    {
        return FAS_ERR_INVALID;
    }

    if (device->sector_count >
        ((uint64_t)-1) / device->sector_size)
    {
        return FAS_ERR_INVALID;
    }

    capacity_bytes =
        device->sector_count * (uint64_t)device->sector_size;

    if (capacity_bytes < device->sector_size)
    {
        return FAS_ERR_INVALID;
    }

    if (device->writable && device->write == NULL)
    {
        return FAS_ERR_INVALID;
    }

    for (i = 0u; i < FAS_MAX_DEVICES; ++i)
    {
        if (!fas_devices[i].registered)
        {
            break;
        }
    }

    if (i >= FAS_MAX_DEVICES)
    {
        return FAS_ERR_NO_SPACE;
    }

    slot = &fas_devices[i];

    memset(slot, 0, sizeof(*slot));

    slot->block = *device;
    slot->registered = true;
    slot->mounted = false;

    *device_id = i;

    return FAS_OK;
}

FAS_Status fas_unregister_device(uint32_t device_id)
{
    FAS_DeviceSlot *slot = fas_get_slot(device_id);

    if (slot == NULL)
    {
        return FAS_ERR_NO_DEVICE;
    }

    if (slot->mounted)
    {
        return FAS_ERR_BUSY;
    }

    fas_catalog_cache_invalidate(slot);

    memset(slot, 0, sizeof(*slot));

    return FAS_OK;
}

FAS_Status fas_get_device_info(
    uint32_t device_id,
    FAS_DeviceInfo *info
)
{
    FAS_DeviceSlot *slot = fas_get_slot(device_id);

    if (slot == NULL)
    {
        return FAS_ERR_NO_DEVICE;
    }

    if (info == NULL)
    {
        return FAS_ERR_INVALID;
    }

    memset(info, 0, sizeof(*info));

    info->device_id = device_id;
    info->sector_size = slot->block.sector_size;
    info->sector_count = slot->block.sector_count;

    info->capacity_bytes =
        slot->block.sector_count *
        (uint64_t)slot->block.sector_size;

    info->region_start_lba = slot->region_start_lba;
    info->region_sector_count = slot->region_sector_count;

    info->flags = slot->flags;
    info->present = slot->registered;
    info->writable = slot->block.writable;
    info->mounted = slot->mounted;

    return FAS_OK;
}

FAS_Status fas_format(
    uint32_t device_id,
    uint64_t start_lba,
    uint64_t sector_count
)
{
    FAS_DeviceSlot *slot = fas_get_slot(device_id);
    FAS_DeviceSlot format_slot;
    FAS_Status status;
    uint8_t *sector;
    uint64_t backup_lba;

    if (slot == NULL)
    {
        return FAS_ERR_NO_DEVICE;
    }

    if (slot->mounted)
    {
        return FAS_ERR_BUSY;
    }

    if (!slot->block.writable || slot->block.write == NULL)
    {
        return FAS_ERR_READ_ONLY;
    }

    if (sector_count < 2u ||
        !fas_valid_range(
            start_lba,
            sector_count,
            slot->block.sector_count))
    {
        return FAS_ERR_INVALID;
    }

    fas_catalog_cache_invalidate(slot);

    {
        uint32_t catalog_sectors = (uint32_t)(
            ((uint64_t)FAS32_CATALOG_ENTRIES * FAS32_OBJECT_RECORD_BYTES
             + slot->block.sector_size - 1u) / slot->block.sector_size
        );
        uint64_t catalog_end = (uint64_t)FAS_CATALOG_LBA + catalog_sectors;
        uint8_t *catalog_zero;

        if (catalog_end > sector_count - 1u)
        {
            return FAS_ERR_NO_SPACE;
        }

        catalog_zero = (uint8_t *)fas_alloc_buffer(
            (size_t)catalog_sectors * slot->block.sector_size
        );

        if (catalog_zero == NULL)
        {
            return FAS_ERR_NO_SPACE;
        }

        memset(
            catalog_zero,
            0,
            (size_t)catalog_sectors * slot->block.sector_size
        );

        status = fas_block_write(
            slot,
            start_lba + FAS_CATALOG_LBA,
            catalog_sectors,
            catalog_zero
        );

        if (status != FAS_OK)
        {
            fas_free_buffer(catalog_zero);
            return status;
        }

        if (slot->block.flush != NULL)
        {
            status = slot->block.flush(slot->block.context);

            if (status != FAS_OK)
            {
                fas_free_buffer(catalog_zero);
                return status;
            }
        }

        fas_free_buffer(catalog_zero);
    }

    sector = (uint8_t *)fas_alloc_buffer(
        slot->block.sector_size
    );

    if (sector == NULL)
    {
        return FAS_ERR_NO_SPACE;
    }

    format_slot = *slot;

    format_slot.region_start_lba = start_lba;
    format_slot.region_sector_count = sector_count;
    format_slot.generation = FAS_SB_GENERATION;

    if (!fas_make_superblock(&format_slot, sector))
    {
        fas_free_buffer(sector);
        return FAS_ERR_INVALID;
    }

    backup_lba = start_lba + sector_count - 1u;

    status = fas_block_write(
        slot,
        backup_lba,
        1u,
        sector
    );

    if (status != FAS_OK)
    {
        fas_free_buffer(sector);
        return status;
    }

    if (slot->block.flush != NULL)
    {
        status = slot->block.flush(slot->block.context);

        if (status != FAS_OK)
        {
            fas_free_buffer(sector);
            return status;
        }
    }

    status = fas_block_write(
        slot,
        start_lba,
        1u,
        sector
    );

    if (status != FAS_OK)
    {
        fas_free_buffer(sector);
        return status;
    }

    if (slot->block.flush != NULL)
    {
        status = slot->block.flush(slot->block.context);

        if (status != FAS_OK)
        {
            fas_free_buffer(sector);
            return status;
        }
    }

    slot->region_start_lba = start_lba;
    slot->region_sector_count = sector_count;
    slot->generation = FAS_SB_GENERATION;
    slot->flags = 0u;

    fas_free_buffer(sector);

    return FAS_OK;
}

FAS_Status fas_mount_region(
    uint32_t device_id,
    uint64_t start,
    uint64_t count)
{
    FAS_DeviceSlot *slot = fas_get_slot(device_id);
    FAS_Status status;
    uint8_t *primary = NULL;
    uint8_t *backup = NULL;
    uint64_t primary_generation = 0u;
    uint64_t backup_generation = 0u;
    bool primary_read_ok;
    bool backup_read_ok;
    bool primary_has_magic;
    bool backup_has_magic;
    bool primary_valid;
    bool backup_valid;

    if (slot == NULL)
        return FAS_ERR_NO_DEVICE;

    if (slot->mounted)
        return FAS_ERR_ALREADY_MOUNTED;

    fas_catalog_cache_invalidate(slot);

    if (count < 2u ||
        !fas_valid_range(start, count, slot->block.sector_count))
        return FAS_ERR_INVALID;

    primary = (uint8_t *)fas_alloc_buffer(slot->block.sector_size);

    if (primary == NULL)
        return FAS_ERR_NO_SPACE;

    backup = (uint8_t *)fas_alloc_buffer(slot->block.sector_size);

    if (backup == NULL)
    {
        fas_free_buffer(primary);
        return FAS_ERR_NO_SPACE;
    }

    status = fas_block_read(slot, start, 1u, primary);
    primary_read_ok = (status == FAS_OK);

    status = fas_block_read(slot, start + count - 1u, 1u, backup);
    backup_read_ok = (status == FAS_OK);

    primary_has_magic = primary_read_ok &&
        memcmp(primary, FAS32_MAGIC, FAS32_MAGIC_BYTES) == 0;

    backup_has_magic = backup_read_ok &&
        memcmp(backup, FAS32_MAGIC, FAS32_MAGIC_BYTES) == 0;

    primary_valid = primary_read_ok &&
        fas_validate_superblock(
            slot, primary, start, count, &primary_generation);

    backup_valid = backup_read_ok &&
        fas_validate_superblock(
            slot, backup, start, count, &backup_generation);

    fas_free_buffer(primary);
    fas_free_buffer(backup);

    if (!primary_valid && !backup_valid)
    {
        if (!primary_read_ok || !backup_read_ok)
            return FAS_ERR_IO;

        if (!primary_has_magic && !backup_has_magic)
            return FAS_ERR_NOT_FOUND;

        return FAS_ERR_CORRUPT;
    }

    if (primary_valid && backup_valid &&
        primary_generation != backup_generation)
        return FAS_ERR_CORRUPT;

    slot->region_start_lba = start;
    slot->region_sector_count = count;
    slot->generation = primary_valid ?
        primary_generation : backup_generation;

    slot->flags = !slot->block.writable ?
        FAS_FLAG_READ_ONLY : 0u;

    slot->mounted = true;

    return FAS_OK;
}

FAS_Status fas_mount_at(
    uint32_t device_id,
    uint64_t start_lba)
{
    FAS_DeviceSlot *slot = fas_get_slot(device_id);
    FAS_Status status;
    uint8_t *buffer;
    uint64_t count;
    FAS32_SuperblockInfo sb;

    if (slot == NULL)
        return FAS_ERR_NO_DEVICE;

    if (slot->mounted)
        return FAS_ERR_ALREADY_MOUNTED;

    if (start_lba >= slot->block.sector_count)
        return FAS_ERR_INVALID;

    fas_catalog_cache_invalidate(slot);

    buffer = (uint8_t *)fas_alloc_buffer(slot->block.sector_size);

    if (buffer == NULL)
        return FAS_ERR_NO_SPACE;

    status = fas_block_read(slot, start_lba, 1u, buffer);

    if (status != FAS_OK)
    {
        fas_free_buffer(buffer);
        return status;
    }

    if (memcmp(buffer, FAS32_MAGIC, FAS32_MAGIC_BYTES) != 0)
    {
        fas_free_buffer(buffer);
        return FAS_ERR_NOT_FOUND;
    }

    count = fas32_get_u64(buffer + FAS32_SB_SECTOR_COUNT_OFFSET);

    if (count < 2u ||
        !fas_valid_range(start_lba, count, slot->block.sector_count))
    {
        fas_free_buffer(buffer);
        return FAS_ERR_CORRUPT;
    }

    if (!fas32_decode_superblock(
            buffer,
            slot->block.sector_size,
            slot->block.sector_size,
            start_lba,
            count,
            &sb))
    {
        fas_free_buffer(buffer);
        return FAS_ERR_CORRUPT;
    }

    fas_free_buffer(buffer);

    return fas_mount_region(device_id, start_lba, count);
}

FAS_Status fas_mount(uint32_t device_id)
{
    return fas_mount_at(device_id, 0u);
}

FAS_Status fas_unmount(uint32_t device_id)
{
    FAS_DeviceSlot *slot = fas_get_slot(device_id);

    FAS_Status status;

    if (slot == NULL)
    {
        return FAS_ERR_NO_DEVICE;
    }

    if (!slot->mounted)
    {
        return FAS_ERR_NOT_MOUNTED;
    }

    if (slot->block.flush != NULL)
    {
        status = slot->block.flush(slot->block.context);

        if (status != FAS_OK)
        {
            return status;
        }
    }

    fas_catalog_cache_invalidate(slot);

    slot->mounted = false;

    return FAS_OK;
}

FAS_Status fas_list(
    uint32_t device_id,
    FAS_ObjectInfo *objects,
    uint32_t capacity,
    uint32_t *count)
{
    FAS_DeviceSlot *slot = fas_get_slot(device_id);
    uint8_t *catalog;
    uint32_t i;
    uint32_t found = 0u;
    FAS_Status status;

    if (slot == NULL)
        return FAS_ERR_NO_DEVICE;

    if (count == NULL ||
        (capacity != 0u && objects == NULL))
        return FAS_ERR_INVALID;

    *count = 0u;

    if (!slot->mounted)
        return FAS_ERR_NOT_MOUNTED;


    status = fas_catalog_cache_get(slot, &catalog);
    if (status != FAS_OK)
        return status;

    for (i = 0u; i < FAS32_CATALOG_ENTRIES; ++i)
    {
        uint8_t *r = fas_catalog_record(catalog, i);
        uint32_t state = fas32_get_u32(r + FAS32_OBJECT_STATE_OFFSET);

        if (state != FAS32_OBJECT_VALID)
            continue;

        if (found < capacity)
        {
            FAS_ObjectInfo *o = &objects[found];

            memset(o, 0, sizeof(*o));
            o->object_id = fas32_get_u32(r + FAS32_OBJECT_ID_OFFSET);

            memcpy(o->name, r + FAS32_OBJECT_NAME_OFFSET, FAS_NAME_MAX + 1u);

            o->size_bytes = fas32_get_u64(r + FAS32_OBJECT_SIZE_OFFSET);
            o->generation = fas32_get_u64(r + FAS32_OBJECT_GENERATION_OFFSET);
            o->extent_count = fas32_get_u32(r + FAS32_OBJECT_EXTENT_COUNT_OFFSET);
            o->flags = fas32_get_u32(r + FAS32_OBJECT_FLAGS_OFFSET);
        }

        ++found;
    }

    *count = found;

    if (found > capacity)
        return FAS_ERR_BUFFER_TOO_SMALL;

    return FAS_OK;
}

FAS_Status fas_get_info(
    uint32_t device_id,
    const char *name,
    FAS_ObjectInfo *info)
{
    FAS_DeviceSlot *slot = fas_get_slot(device_id);
    uint8_t *catalog;
    uint8_t *r;
    int32_t index;
    FAS_Status status;

    if (slot == NULL)
        return FAS_ERR_NO_DEVICE;

    if (!fas32_valid_name(name) || info == NULL)
        return FAS_ERR_INVALID;

    if (!slot->mounted)
        return FAS_ERR_NOT_MOUNTED;

    status = fas_catalog_cache_get(slot, &catalog);
    if (status != FAS_OK)
        return status;

    index = fas_catalog_find_name(catalog, name);
    if (index < 0)
    {
        return FAS_ERR_NOT_FOUND;
    }

    r = fas_catalog_record(catalog, (uint32_t)index);

    if (fas32_get_u32(r + FAS32_OBJECT_STATE_OFFSET) != FAS32_OBJECT_VALID)
    {
        return FAS_ERR_NOT_FOUND;
    }

    memset(info, 0, sizeof(*info));

    info->object_id = fas32_get_u32(r + FAS32_OBJECT_ID_OFFSET);

    memcpy(info->name, r + FAS32_OBJECT_NAME_OFFSET, FAS_NAME_MAX + 1u);

    info->size_bytes = fas32_get_u64(r + FAS32_OBJECT_SIZE_OFFSET);
    info->generation = fas32_get_u64(r + FAS32_OBJECT_GENERATION_OFFSET);
    info->extent_count = fas32_get_u32(r + FAS32_OBJECT_EXTENT_COUNT_OFFSET);
    info->flags = fas32_get_u32(r + FAS32_OBJECT_FLAGS_OFFSET);

    return FAS_OK;
}

FAS_Status fas_create(
    uint32_t device_id,
    const char *name,
    uint64_t size_bytes,
    uint32_t *object_id)
{
    FAS_DeviceSlot *slot = fas_get_slot(device_id);
    uint8_t *catalog;
    uint8_t *r;
    uint64_t units;
    uint64_t start;
    uint32_t i;
    uint32_t free_index = FAS32_CATALOG_ENTRIES;
    uint32_t max_id = 0u;
    FAS_Status status;

    if (slot == NULL)
        return FAS_ERR_NO_DEVICE;

    if (object_id == NULL ||
        !fas32_valid_name(name) ||
        size_bytes == 0u)
        return FAS_ERR_INVALID;

    *object_id = FAS_OBJECT_ID_INVALID;

    if (!slot->mounted)
        return FAS_ERR_NOT_MOUNTED;

    if (!slot->block.writable)
        return FAS_ERR_READ_ONLY;

    if (size_bytes > UINT64_MAX - (FAS_ALLOCATION_UNIT - 1u))
        return FAS_ERR_INVALID;

    units = (size_bytes + FAS_ALLOCATION_UNIT - 1u) /
            FAS_ALLOCATION_UNIT;

    fas_catalog_cache_invalidate(slot);

    status = fas_catalog_load(slot, &catalog);
    if (status != FAS_OK)
        return status;

    status = fas_validate_catalog_records(slot, catalog);
    if (status != FAS_OK)
    {
        fas_free_buffer(catalog);
        return status;
    }

    if (fas_catalog_find_name(catalog, name) >= 0)
    {
        fas_free_buffer(catalog);
        return FAS_ERR_EXISTS;
    }

    for (i = 0u; i < FAS32_CATALOG_ENTRIES; ++i)
    {
        r = fas_catalog_record(catalog, i);

        if (fas32_get_u32(r + FAS32_OBJECT_STATE_OFFSET) == FAS32_OBJECT_FREE)
        {
            if (free_index == FAS32_CATALOG_ENTRIES)
                free_index = i;

            continue;
        }

        {
            uint32_t id = fas32_get_u32(r + FAS32_OBJECT_ID_OFFSET);

            if (id > max_id)
                max_id = id;
        }
    }

    if (free_index == FAS32_CATALOG_ENTRIES)
    {
        fas_free_buffer(catalog);
        return FAS_ERR_NO_SPACE;
    }

    if (max_id == UINT32_MAX)
    {
        fas_free_buffer(catalog);
        return FAS_ERR_NO_SPACE;
    }

    status = fas_find_free_units(slot, catalog, units, &start);
    if (status != FAS_OK)
    {
        fas_free_buffer(catalog);
        return status;
    }

    r = fas_catalog_record(catalog, free_index);
    memset(r, 0, FAS32_OBJECT_RECORD_BYTES);

    fas32_put_u32(r + FAS32_OBJECT_ID_OFFSET, max_id + 1u);
    memcpy(r + FAS32_OBJECT_NAME_OFFSET, name, strlen(name) + 1u);
    fas32_put_u32(r + FAS32_OBJECT_STATE_OFFSET, FAS32_OBJECT_VALID);
    fas32_put_u64(r + FAS32_OBJECT_SIZE_OFFSET, size_bytes);
    fas32_put_u64(r + FAS32_OBJECT_GENERATION_OFFSET, slot->generation + 1u);
    fas32_put_u32(r + FAS32_OBJECT_EXTENT_COUNT_OFFSET, 1u);
    fas32_put_u64(r + FAS32_OBJECT_EXTENTS_OFFSET, start);
    fas32_put_u64(r + FAS32_OBJECT_EXTENTS_OFFSET + 8u, units);

    if (!fas32_validate_object_record(r))
    {
        fas_free_buffer(catalog);
        return FAS_ERR_CORRUPT;
    }

    status = fas_catalog_store(slot, catalog);
    fas_free_buffer(catalog);

    if (status != FAS_OK)
        return status;

    *object_id = max_id + 1u;

    return FAS_OK;
}

FAS_Status fas_read(
    uint32_t device_id,
    uint32_t object_id,
    uint64_t offset,
    uint64_t length,
    void *buffer
)
{
    FAS_DeviceSlot *slot = fas_get_slot(device_id);
    uint8_t *catalog;
    uint8_t *r;
    int32_t index;

    FAS_Status status;

    if (slot == NULL)
        return FAS_ERR_NO_DEVICE;

    if (object_id == FAS_OBJECT_ID_INVALID || (length != 0u && buffer == NULL))
    {
        return FAS_ERR_INVALID;
    }

    if (!slot->mounted)
        return FAS_ERR_NOT_MOUNTED;

    if (length == 0u)
        return FAS_OK;

    // Get cached catalog.
    status = fas_catalog_cache_get(slot, &catalog);

    if (status != FAS_OK)
        return status;

    index = fas_catalog_find_id(catalog, object_id);

    if (index < 0)
        return FAS_ERR_NOT_FOUND;

    r = fas_catalog_record(catalog, (uint32_t)index);

    if (fas32_get_u32(r + FAS32_OBJECT_STATE_OFFSET) != FAS32_OBJECT_VALID)
    {
        return FAS_ERR_NOT_FOUND;
    }

    return fas_transfer_object(
        slot,
        r,
        offset,
        length,
        buffer,
        false,
        false
    );
}

static FAS_Status fas_write_internal(
    uint32_t device_id,
    uint32_t object_id,
    uint64_t offset,
    uint64_t length,
    const void *buffer,
    bool flush_after_write)
{
    FAS_DeviceSlot *slot = fas_get_slot(device_id);
    uint8_t *catalog;
    uint8_t *r;
    int32_t index;
    FAS_Status status;

    if (slot == NULL)
        return FAS_ERR_NO_DEVICE;

    if (object_id == FAS_OBJECT_ID_INVALID ||
        (length != 0u && buffer == NULL))
        return FAS_ERR_INVALID;

    if (!slot->mounted)
        return FAS_ERR_NOT_MOUNTED;

    if (!slot->block.writable)
        return FAS_ERR_READ_ONLY;

    if (length == 0u)
        return FAS_OK;

    status = fas_catalog_cache_get(slot, &catalog);

    if (status != FAS_OK)
        return status;

    index = fas_catalog_find_id(catalog, object_id);

    if (index < 0)
        return FAS_ERR_NOT_FOUND;

    r = fas_catalog_record(catalog, (uint32_t)index);

    if (fas32_get_u32(r + FAS32_OBJECT_STATE_OFFSET) !=
        FAS32_OBJECT_VALID)
    {
        return FAS_ERR_NOT_FOUND;
    }

    return fas_transfer_object(
        slot,
        r,
        offset,
        length,
        (void *)buffer,
        true,
        flush_after_write
    );
}

FAS_Status fas_write(
    uint32_t device_id,
    uint32_t object_id,
    uint64_t offset,
    uint64_t length,
    const void *buffer)
{
    return fas_write_internal(
        device_id,
        object_id,
        offset,
        length,
        buffer,
        false
        //true  // hm...
    );
}

FAS_Status fas_delete(
    uint32_t device_id,
    const char *name
)
{
    FAS_DeviceSlot *slot = fas_get_slot(device_id);
    uint8_t *catalog;
    uint8_t *record;
    int32_t index;
    FAS_Status status;

    if (slot == NULL)
        return FAS_ERR_NO_DEVICE;

    if (!fas32_valid_name(name))
        return FAS_ERR_INVALID;

    if (!slot->mounted)
        return FAS_ERR_NOT_MOUNTED;

    if (!slot->block.writable)
        return FAS_ERR_READ_ONLY;

    fas_catalog_cache_invalidate(slot);

    status = fas_catalog_load(slot, &catalog);
    if (status != FAS_OK)
        return status;

    status = fas_validate_catalog_records(slot, catalog);
    if (status != FAS_OK)
    {
        fas_free_buffer(catalog);
        return status;
    }

    index = fas_catalog_find_name(catalog, name);

    if (index < 0)
    {
        fas_free_buffer(catalog);
        return FAS_ERR_NOT_FOUND;
    }

    record = fas_catalog_record(catalog, (uint32_t)index);

    if (fas32_get_u32(record + FAS32_OBJECT_STATE_OFFSET) != FAS32_OBJECT_VALID)
    {
        fas_free_buffer(catalog);
        return FAS_ERR_NOT_FOUND;
    }

    memset(record, 0, FAS32_OBJECT_RECORD_BYTES);

    status = fas_catalog_store(slot, catalog);
    fas_free_buffer(catalog);

    if (status != FAS_OK)
        return status;

    return FAS_OK;
}

//TODO calculate a checksum or compare the data against an expected value?
FAS_Status fas_verify(
    uint32_t device_id,
    const char *name)
{
    FAS_DeviceSlot *slot = fas_get_slot(device_id);
    uint8_t *catalog = NULL;
    uint8_t *record;
    uint8_t *buffer = NULL;
    int32_t index;
    uint32_t sector_size;
    uint64_t size;
    uint64_t unit;
    uint64_t units;
    uint64_t total_units;
    uint64_t first_unit;
    uint64_t object_bytes;
    uint64_t absolute;
    uint64_t region_bytes;
    uint64_t buffer_bytes;
    uint64_t position;
    uint64_t remaining;
    FAS_Status status;

    if (slot == NULL)
        return FAS_ERR_NO_DEVICE;

    if (!fas32_valid_name(name))
        return FAS_ERR_INVALID;

    if (!slot->mounted)
        return FAS_ERR_NOT_MOUNTED;

    sector_size = slot->block.sector_size;

    if (sector_size == 0u ||
        slot->region_sector_count < 2u ||
        FAS_MAX_TRANSFER_SECTORS == 0u)
    {
        return FAS_ERR_CORRUPT;
    }

    status = fas_catalog_cache_get(slot, &catalog);

    if (status != FAS_OK)
        return status;

    index = fas_catalog_find_name(catalog, name);

    if (index < 0)
        return FAS_ERR_NOT_FOUND;

    record = fas_catalog_record(catalog, (uint32_t)index);

    if (fas32_get_u32(record + FAS32_OBJECT_STATE_OFFSET) !=
        FAS32_OBJECT_VALID)
    {
        return FAS_ERR_NOT_FOUND;
    }

    size = fas32_get_u64(record + FAS32_OBJECT_SIZE_OFFSET);

    if (size == 0u)
        return FAS_ERR_CORRUPT;

    if (fas32_get_u32(record + FAS32_OBJECT_EXTENT_COUNT_OFFSET) != 1u)
        return FAS_ERR_CORRUPT;

    unit = fas32_get_u64(
        record + FAS32_OBJECT_EXTENTS_OFFSET);

    units = fas32_get_u64(
        record + FAS32_OBJECT_EXTENTS_OFFSET + 8u);

    total_units = fas_data_unit_count(slot);
    first_unit = fas_data_first_unit(slot);

    if (first_unit == UINT64_MAX ||
        unit >= total_units ||
        units == 0u ||
        units > total_units - unit ||
        unit > UINT64_MAX - first_unit)
    {
        return FAS_ERR_CORRUPT;
    }

    if (units > UINT64_MAX / FAS_ALLOCATION_UNIT)
        return FAS_ERR_CORRUPT;

    object_bytes = units * (uint64_t)FAS_ALLOCATION_UNIT;

    if (size > object_bytes ||
        first_unit + unit > UINT64_MAX / FAS_ALLOCATION_UNIT)
    {
        return FAS_ERR_CORRUPT;
    }

    absolute =
        (first_unit + unit) *
        (uint64_t)FAS_ALLOCATION_UNIT;

    if (slot->region_sector_count - 1u >
        UINT64_MAX / sector_size)
    {
        return FAS_ERR_CORRUPT;
    }

    region_bytes =
        (slot->region_sector_count - 1u) *
        (uint64_t)sector_size;

    if (absolute >= region_bytes ||
        size > region_bytes - absolute)
    {
        return FAS_ERR_CORRUPT;
    }

    buffer_bytes =
        (uint64_t)FAS_MAX_TRANSFER_SECTORS *
        (uint64_t)sector_size;

    if (buffer_bytes > SIZE_MAX)
        return FAS_ERR_NO_SPACE;

    buffer = (uint8_t *)fas_alloc_buffer((size_t)buffer_bytes);

    if (buffer == NULL)
        return FAS_ERR_NO_SPACE;

    position = 0u;
    remaining = size;
    status = FAS_OK;

    while (remaining != 0u)
    {
        uint64_t current;
        uint64_t lba_offset;
        uint64_t physical_lba;
        uint64_t full_sectors;
        uint64_t bytes;
        uint32_t batch;
        uint32_t in_sector;

        if (absolute > UINT64_MAX - position)
        {
            status = FAS_ERR_CORRUPT;
            break;
        }

        current = absolute + position;
        lba_offset = current / sector_size;
        in_sector = (uint32_t)(current % sector_size);

        if (lba_offset >= slot->region_sector_count - 1u ||
            slot->region_start_lba > UINT64_MAX - lba_offset)
        {
            status = FAS_ERR_CORRUPT;
            break;
        }

        physical_lba = slot->region_start_lba + lba_offset;

        if (in_sector != 0u || remaining < sector_size)
        {
            status = fas_block_read(
                slot,
                physical_lba,
                1u,
                buffer
            );

            if (status != FAS_OK)
                break;

            bytes = (uint64_t)sector_size - in_sector;

            if (bytes > remaining)
                bytes = remaining;

            position += bytes;
            remaining -= bytes;

            continue;
        }

        full_sectors = remaining / sector_size;

        batch = (full_sectors > FAS_MAX_TRANSFER_SECTORS)
            ? FAS_MAX_TRANSFER_SECTORS
            : (uint32_t)full_sectors;

        if (batch == 0u)
        {
            status = FAS_ERR_CORRUPT;
            break;
        }

        bytes = (uint64_t)batch * sector_size;

        status = fas_block_read(
            slot,
            physical_lba,
            batch,
            buffer
        );

        if (status != FAS_OK)
            break;

        position += bytes;
        remaining -= bytes;
    }

    fas_free_buffer(buffer);

    return status;
}

FAS_Status fas_copy(
    uint32_t source_device,
    const char *source_name,
    uint32_t destination_device,
    const char *destination_name
)
{
    enum
    {
        FAS_COPY_BUFFER_SIZE = 1 * 1024 * 1024    // NOTE: we got 8 MiB Stack size!
    };

    FAS_DeviceSlot *source;
    FAS_DeviceSlot *destination;

    FAS_ObjectInfo source_info;

    uint32_t destination_object_id;

    uint64_t offset;
    uint64_t remaining;
    uint64_t chunk;

    uint8_t buffer[FAS_COPY_BUFFER_SIZE];

    FAS_Status status;

    source = fas_get_slot(source_device);
    destination = fas_get_slot(destination_device);

    if (source == NULL || destination == NULL)
        return FAS_ERR_NO_DEVICE;

    if (!fas32_valid_name(source_name) ||
        !fas32_valid_name(destination_name))
    {
        return FAS_ERR_INVALID;
    }

    if (!source->mounted || !destination->mounted)
        return FAS_ERR_NOT_MOUNTED;

    if (!destination->block.writable)
        return FAS_ERR_READ_ONLY;

    status = fas_get_info(
        source_device,
        source_name,
        &source_info
    );

    if (status != FAS_OK)
        return status;

    if (source_info.size_bytes == 0u)
        return FAS_ERR_CORRUPT;

    status = fas_create(
        destination_device,
        destination_name,
        source_info.size_bytes,
        &destination_object_id
    );

    if (status != FAS_OK)
        return status;

    offset = 0u;
    remaining = source_info.size_bytes;

    while (remaining != 0u)
    {
        chunk = remaining;

        if (chunk > (uint64_t)sizeof(buffer))
            chunk = (uint64_t)sizeof(buffer);

        status = fas_read(
            source_device,
            source_info.object_id,
            offset,
            chunk,
            buffer
        );

        if (status != FAS_OK)
        {

            (void)fas_delete(
                destination_device,
                destination_name
            );

            return status;
        }

        status = fas_write_internal(
            destination_device,
            destination_object_id,
            offset,
            chunk,
            buffer,
            false
        );

        if (status != FAS_OK)
        {
            (void)fas_delete(
                destination_device,
                destination_name
            );

            return status;
        }

        offset += chunk;
        remaining -= chunk;
    }

    status = fas_sync(destination_device);

    if (status != FAS_OK)
    {
        (void)fas_delete(
            destination_device,
            destination_name
        );

        return status;
    }

    return FAS_OK;

}

FAS_Status fas_sync(uint32_t device_id)
{
    FAS_DeviceSlot *slot = fas_get_slot(device_id);

    if (slot == NULL)
    {
        return FAS_ERR_NO_DEVICE;
    }

    if (!slot->mounted)
    {
        return FAS_ERR_NOT_MOUNTED;
    }

    return fas_device_flush(device_id);
}

const char *fas_status_string(FAS_Status status)
{
    switch (status)
    {
        case FAS_OK:
            return "OK";

        case FAS_ERR_INVALID:
            return "Invalid argument";

        case FAS_ERR_NOT_READY:
            return "FAS not initialized";

        case FAS_ERR_NOT_FOUND:
            return "Object not found";

        case FAS_ERR_EXISTS:
            return "Object already exists";

        case FAS_ERR_NO_SPACE:
            return "No space available";

        case FAS_ERR_TOO_FRAGMENTED:
            return "Too fragmented";

        case FAS_ERR_READ_ONLY:
            return "Read-only device";

        case FAS_ERR_IO:
            return "Device I/O error";

        case FAS_ERR_CORRUPT:
            return "Corrupt metadata or data";

        case FAS_ERR_UNSUPPORTED:
            return "Unsupported operation or format";

        case FAS_ERR_BUFFER_TOO_SMALL:
            return "Buffer too small";

        case FAS_ERR_BUSY:
            return "Device busy";

        case FAS_ERR_NO_DEVICE:
            return "No such device";

        case FAS_ERR_NOT_MOUNTED:
            return "Device not mounted";

        case FAS_ERR_ALREADY_MOUNTED:
            return "Device already mounted";

        case FAS_ERR_NOT_IMPLEMENTED:
            return "Not implemented";

        default:
            return "Unknown FAS status";
    }
}
