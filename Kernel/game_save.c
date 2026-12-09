
// game_save.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "game_save.h"
#include "kprintf.h"
#include "pool.h"

#include <stddef.h>
#include <string.h>


//BEGIN Hyperwurm Data
#define GAME_SAVE_MAGIC             0x5755524Du
#define GAME_SAVE_VERSION            1u
#define GAME_SAVE_HEADER_BYTES       16u
#define GAME_SAVE_MAX_PAYLOAD_BYTES  (GAME_SAVE_OBJECT_BYTES - GAME_SAVE_HEADER_BYTES)

static GameSaveProvider g_game_save_provider;
static uint32_t g_game_save_object_id = FAS_OBJECT_ID_INVALID;
static bool g_game_save_provider_registered;
static bool g_game_save_snapshot_valid;     // TODO: Associate the RAM snapshot with its own object name; e.g. add: static char g_game_save_snapshot_name[GAME_SAVE_NAME_BYTES];
static uint8_t g_game_save_snapshot[GAME_SAVE_MAX_PAYLOAD_BYTES];
static uint32_t g_game_save_snapshot_size;

static bool g_game_save_ready;
static bool g_game_save_transition_attempted;
static bool g_game_save_device_known;

#define GAME_SAVE_NAME_BYTES        64u
static char g_game_save_object_name[GAME_SAVE_NAME_BYTES];  // persistent-in-RAM object name
//END Hyperwurm Data

static bool g_game_save_volume_ready;

//NOTE: more SRAM code -> clown_frontend.c
//BEGIN Genesis SRAM Data
static uint32_t g_game_save_genesis_object_id = FAS_OBJECT_ID_INVALID;

static void game_save_genesis_put_u32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static uint32_t game_save_genesis_get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t game_save_genesis_checksum_update(uint32_t hash, const uint8_t *data, size_t size)
{
    size_t i;

    for (i = 0u; i < size; ++i)
    {
        hash ^= data[i];
        hash *= 16777619u;
    }

    return hash;
}

static FAS_Status game_save_genesis_resolve(bool create_if_missing, uint32_t *object_id)
{
    FAS_Status status;
    FAS_ObjectInfo info;
    uint32_t id = FAS_OBJECT_ID_INVALID;

    if (object_id == NULL)  return FAS_ERR_INVALID;

    if (!g_game_save_volume_ready) return FAS_ERR_NOT_READY;

    if (g_game_save_genesis_object_id != FAS_OBJECT_ID_INVALID)
    {
        *object_id = g_game_save_genesis_object_id;
        return FAS_OK;
    }

    status = fas_get_info(GAME_SAVE_DEVICE_ID, GAME_SAVE_GENESIS_OBJECT_NAME, &info);

    if (status == FAS_ERR_NOT_FOUND)
    {
        if (!create_if_missing) return FAS_ERR_NOT_FOUND;

        status = fas_create(GAME_SAVE_DEVICE_ID, GAME_SAVE_GENESIS_OBJECT_NAME, GAME_SAVE_GENESIS_OBJECT_BYTES, &id);

        if (status != FAS_OK)   return status;

        kprintf("GameSave: created %s\n", GAME_SAVE_GENESIS_OBJECT_NAME);
    }
    else if (status == FAS_OK)
    {
        if (info.size_bytes != GAME_SAVE_GENESIS_OBJECT_BYTES)  return FAS_ERR_CORRUPT;

        id = info.object_id;
    }
    else
    {
        return status;
    }

    if (id == FAS_OBJECT_ID_INVALID)    return FAS_ERR_CORRUPT;

    g_game_save_genesis_object_id = id;
    *object_id = id;

    return FAS_OK;
}

FAS_Status game_save_genesis_load(void *buffer, size_t capacity, size_t *bytes_read)
{
    uint8_t header[GAME_SAVE_GENESIS_HEADER_BYTES];
    uint32_t object_id, version, payload_size, expected_checksum, checksum;
    FAS_Status status;

    if (bytes_read != NULL) *bytes_read = 0u;
    if (buffer == NULL || bytes_read == NULL) return FAS_ERR_INVALID;

    status = game_save_genesis_resolve(false, &object_id);
    if (status != FAS_OK) return status;

    status = fas_read(GAME_SAVE_DEVICE_ID, object_id, 0u, sizeof(header), header);
    if (status != FAS_OK) return status;

    if (game_save_genesis_get_u32(header) == 0u || game_save_genesis_get_u32(header) == 0xFFFFFFFFu)
        return FAS_ERR_NOT_FOUND;

    if (game_save_genesis_get_u32(header) != GAME_SAVE_GENESIS_MAGIC)
        return FAS_ERR_CORRUPT;

    version = game_save_genesis_get_u32(header + 4u);
    payload_size = game_save_genesis_get_u32(header + 8u);
    expected_checksum = game_save_genesis_get_u32(header + 12u);

    if (version != GAME_SAVE_GENESIS_VERSION || payload_size == 0u || payload_size > GAME_SAVE_GENESIS_MAX_BYTES)
        return FAS_ERR_CORRUPT;

    if (capacity < (size_t)payload_size)
        return FAS_ERR_BUFFER_TOO_SMALL;

    status = fas_read(GAME_SAVE_DEVICE_ID, object_id, GAME_SAVE_GENESIS_HEADER_BYTES, payload_size, buffer);

    if (status != FAS_OK) return status;

    checksum = game_save_genesis_checksum_update(2166136261u, (const uint8_t *)buffer, (size_t)payload_size);

    if (checksum != expected_checksum)
    {
        memset(buffer, 0, (size_t)payload_size);
        return FAS_ERR_CORRUPT;
    }

    *bytes_read = (size_t)payload_size;
    return FAS_OK;
}

static FAS_Status game_save_genesis_verify(uint32_t object_id, const void *expected, size_t size)
{
    uint8_t *actual;
    FAS_Status status;

    if (expected == NULL || size == 0u || size > GAME_SAVE_GENESIS_MAX_BYTES) return FAS_ERR_INVALID;

    actual = (uint8_t *)pool_alloc(size);

    if (actual == NULL) return FAS_ERR_NO_SPACE;

    status = fas_read(GAME_SAVE_DEVICE_ID, object_id, GAME_SAVE_GENESIS_HEADER_BYTES, size, actual);

    if (status == FAS_OK && memcmp(actual, expected, size) != 0)    status = FAS_ERR_CORRUPT;

    if (!pool_free(actual))
    {
        kprintf("GameSave: pool_free failed in genesis verify\n");

        if (status == FAS_OK)   status = FAS_ERR_CORRUPT;
    }

    return status;
}

FAS_Status game_save_genesis_store(const void *buffer, size_t size)
{
    uint8_t header[GAME_SAVE_GENESIS_HEADER_BYTES];
    uint32_t object_id;
    uint32_t checksum;
    FAS_Status status;

    if (buffer == NULL || size == 0u || size > GAME_SAVE_GENESIS_MAX_BYTES) return FAS_ERR_INVALID;

    status = game_save_genesis_resolve(true, &object_id);

    if (status != FAS_OK)   return status;

    checksum = game_save_genesis_checksum_update(2166136261u, (const uint8_t *)buffer, size);

    status = fas_write(
        GAME_SAVE_DEVICE_ID,
        object_id,
        GAME_SAVE_GENESIS_HEADER_BYTES,
        size,
        buffer
    );

    if (status != FAS_OK)
    {
        kprintf("GameSave: GenesisData payload write failed: %s\n", fas_status_string(status));
        return status;
    }

    game_save_genesis_put_u32(header, GAME_SAVE_GENESIS_MAGIC);
    game_save_genesis_put_u32(header + 4u, GAME_SAVE_GENESIS_VERSION);
    game_save_genesis_put_u32(header + 8u, (uint32_t)size);
    game_save_genesis_put_u32(header + 12u, checksum);

    status = fas_write(
        GAME_SAVE_DEVICE_ID,
        object_id,
        0u,
        sizeof(header),
        header
    );

    if (status != FAS_OK)
    {
        kprintf("GameSave: GenesisData header write failed: %s\n", fas_status_string(status));
        return status;
    }

    status = fas_sync(GAME_SAVE_DEVICE_ID);
    if (status != FAS_OK)
    {
        kprintf("GameSave: GenesisData sync failed: %s\n", fas_status_string(status));
        return status;
    }

    status = game_save_genesis_verify(object_id, buffer, size); // read-back verification
    if (status != FAS_OK)
    {
        kprintf("GameSave: GenesisData verification failed: %s\n", fas_status_string(status));
        return status;
    }

    return FAS_OK;
}
//END Genesis SRAM Data

// copies the latest WurmScore into kernel-owned RAM.
static bool game_save_capture_snapshot(void)
{
    uint8_t payload[GAME_SAVE_MAX_PAYLOAD_BYTES];
    uint32_t payload_size = 0u;

    if (!g_game_save_provider_registered || !g_game_save_ready)                                                         return false;
    if (!g_game_save_provider.export_data(g_game_save_provider.context, payload, sizeof(payload), &payload_size))       return false;
    if (payload_size == 0u || payload_size > g_game_save_provider.max_payload_size || payload_size > sizeof(payload))   return false;

    memcpy(g_game_save_snapshot, payload, payload_size);

    g_game_save_snapshot_size = payload_size;
    g_game_save_snapshot_valid = true;

    return true;
}

static uint32_t game_save_checksum(const uint8_t *data, uint32_t size)
{
    uint32_t hash = 2166136261u;

    for (uint32_t i = 0; i < size; ++i)
    {
        hash ^= data[i];
        hash *= 16777619u;
    }

    return hash;
}

static void game_save_put_u32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static uint32_t game_save_get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] |
    ((uint32_t)p[1] << 8) |
    ((uint32_t)p[2] << 16) |
    ((uint32_t)p[3] << 24);
}

static FAS_Status game_save_resolve(bool create_if_missing)
{
    FAS_Status status;
    FAS_ObjectInfo info;
    uint32_t object_id = FAS_OBJECT_ID_INVALID;

    if (!g_game_save_volume_ready)
        return FAS_ERR_NOT_READY;

    if (g_game_save_object_name[0] == '\0')
        return FAS_ERR_NOT_READY;

    if (g_game_save_object_id != FAS_OBJECT_ID_INVALID)
        return FAS_OK;

    status = fas_get_info(
        GAME_SAVE_DEVICE_ID,
        g_game_save_object_name,
        &info);

    if (status == FAS_ERR_NOT_FOUND)
    {
        if (!create_if_missing)
            return FAS_ERR_NOT_FOUND;

        status = fas_create(
            GAME_SAVE_DEVICE_ID,
            g_game_save_object_name,
            GAME_SAVE_OBJECT_BYTES,
            &object_id);

        if (status != FAS_OK)
            return status;

        kprintf("GameSave: created %s\n",
                g_game_save_object_name);
    }
    else if (status == FAS_OK)
    {
        if (info.size_bytes != GAME_SAVE_OBJECT_BYTES)
            return FAS_ERR_CORRUPT;

        object_id = info.object_id;
    }
    else
    {
        return status;
    }

    if (object_id == FAS_OBJECT_ID_INVALID)
        return FAS_ERR_CORRUPT;

    g_game_save_object_id = object_id;
    return FAS_OK;
}

bool game_save_register_provider(const GameSaveProvider *provider)
{
    FAS_Status status;

    if (provider == NULL ||
        provider->object_name == NULL ||
        provider->object_name[0] == '\0' ||
        provider->max_payload_size == 0u ||
        provider->max_payload_size > GAME_SAVE_MAX_PAYLOAD_BYTES ||
        provider->export_data == NULL ||
        provider->import_data == NULL)
        return false;

    if (!g_game_save_ready || !g_game_save_volume_ready)
        return false;

    if (g_game_save_provider_registered)
        return false;

    size_t name_length = strlen(provider->object_name);

    if (name_length >= sizeof(g_game_save_object_name))
        return false;

    memcpy(g_game_save_object_name, provider->object_name, name_length + 1u);

    g_game_save_provider = *provider;
    g_game_save_provider_registered = true;
    g_game_save_object_id = FAS_OBJECT_ID_INVALID;

    status = game_save_resolve(true);

    if (status != FAS_OK)
    {
        memset(&g_game_save_provider, 0, sizeof(g_game_save_provider));
        memset(g_game_save_object_name, 0, sizeof(g_game_save_object_name));
        g_game_save_provider_registered = false;
        return false;
    }

    if (!game_save_load())
        kprintf("GameSave: no valid save found for %s\n",
                provider->object_name);

    return true;
}

bool game_save_unregister_provider(void)
{
    if (!g_game_save_provider_registered)   return false;
    if (!game_save_capture_snapshot())      kprintf("GameSave: RAM checkpoint failed for %s\n", g_game_save_object_name);

    memset(&g_game_save_provider, 0, sizeof(g_game_save_provider));

    g_game_save_provider_registered = false;
    g_game_save_object_id = FAS_OBJECT_ID_INVALID;

    return true;
}

static bool game_save_flush_snapshot(void)
{
    uint8_t buffer[GAME_SAVE_OBJECT_BYTES];
    uint32_t checksum;
    FAS_Status status;

    if (!g_game_save_ready || !g_game_save_snapshot_valid ||
        g_game_save_snapshot_size == 0u ||
        g_game_save_object_name[0] == '\0')
        return false;

    status = game_save_resolve(true);

    if (status != FAS_OK)
    {
        kprintf("GameSave: object resolve failed: %s\n",
                fas_status_string(status));
        return false;
    }

    memset(buffer, 0, sizeof(buffer));

    checksum = game_save_checksum(
        g_game_save_snapshot,
        g_game_save_snapshot_size);

    game_save_put_u32(buffer, GAME_SAVE_MAGIC);
    game_save_put_u32(buffer + 4u, GAME_SAVE_VERSION);
    game_save_put_u32(buffer + 8u, g_game_save_snapshot_size);
    game_save_put_u32(buffer + 12u, checksum);

    memcpy(
        buffer + GAME_SAVE_HEADER_BYTES,
        g_game_save_snapshot,
        g_game_save_snapshot_size);

    status = fas_write(
        GAME_SAVE_DEVICE_ID,
        g_game_save_object_id,
        0u,
        sizeof(buffer),
        buffer);

    if (status != FAS_OK)
    {
        kprintf("GameSave: write failed: %s\n",
                fas_status_string(status));
        return false;
    }

    status = fas_sync(GAME_SAVE_DEVICE_ID);

    if (status != FAS_OK)
    {
        kprintf("GameSave: sync failed: %s\n",
                fas_status_string(status));
        return false;
    }

    kprintf("GameSave: %s saved\n", g_game_save_object_name);

    return true;
}

bool game_save_store(void)
{
    if (g_game_save_provider_registered)
    {
        if (!game_save_capture_snapshot())
            return false;
    }

    return game_save_flush_snapshot();
}

bool game_save_load(void)
{
    uint8_t buffer[GAME_SAVE_OBJECT_BYTES];
    uint32_t magic;
    uint32_t version;
    uint32_t payload_size;
    uint32_t checksum;
    FAS_Status status;

    if (!g_game_save_provider_registered || !g_game_save_ready)
        return false;

    if (g_game_save_snapshot_valid && g_game_save_snapshot_size != 0u && g_game_save_snapshot_size <= g_game_save_provider.max_payload_size)
    {
        if (!g_game_save_provider.import_data(g_game_save_provider.context, g_game_save_snapshot, g_game_save_snapshot_size))   return false;

        kprintf("GameSave: %s restored from RAM\n", g_game_save_provider.object_name);
        return true;
    }

    status = game_save_resolve(false);

    if (status == FAS_ERR_NOT_FOUND)
        return false;

    if (status != FAS_OK)
        return false;

    status = fas_read(
        GAME_SAVE_DEVICE_ID,
        g_game_save_object_id,
        0u,
        sizeof(buffer),
        buffer);

    if (status != FAS_OK)
        return false;

    magic = game_save_get_u32(buffer);
    version = game_save_get_u32(buffer + 4u);
    payload_size = game_save_get_u32(buffer + 8u);
    checksum = game_save_get_u32(buffer + 12u);

    if (magic != GAME_SAVE_MAGIC ||
        version != GAME_SAVE_VERSION ||
        payload_size == 0u ||
        payload_size > g_game_save_provider.max_payload_size ||
        payload_size > GAME_SAVE_MAX_PAYLOAD_BYTES)
        return false;

    if (game_save_checksum(
        buffer + GAME_SAVE_HEADER_BYTES,
        payload_size) != checksum)
        return false;

    if (!g_game_save_provider.import_data(
        g_game_save_provider.context,
        buffer + GAME_SAVE_HEADER_BYTES,
        payload_size))
        return false;

    memcpy(
        g_game_save_snapshot,
        buffer + GAME_SAVE_HEADER_BYTES,
        payload_size);

    g_game_save_snapshot_size = payload_size;
    g_game_save_snapshot_valid = true;

    kprintf("GameSave: %s loaded\n",
            g_game_save_provider.object_name);

    return true;
}

FAS_Status game_save_init(void)
{
    FAS_Status status;
    FAS_DeviceInfo info;
    uint64_t region_sectors;

    g_game_save_ready = false;
    g_game_save_volume_ready = false;
    g_game_save_object_id = FAS_OBJECT_ID_INVALID;
    g_game_save_genesis_object_id = FAS_OBJECT_ID_INVALID;
    g_game_save_snapshot_valid = false;
    g_game_save_transition_attempted = false;
    g_game_save_device_known = false;   // best-effort

    status = fas_get_device_info(GAME_SAVE_DEVICE_ID, &info);

    if (status != FAS_OK)
    {
        kprintf("GameSave: device unavailable: %s\n", fas_status_string(status));
        return status;
    }

    g_game_save_device_known = true;

    if (!info.present || !info.writable || info.sector_size == 0u || info.sector_count <= GAME_SAVE_START_LBA + 1u)
    {
        kprintf("GameSave: device is not suitable for saving\n");
        return FAS_ERR_NOT_READY;
    }


    if (info.sector_count < GAME_SAVE_START_LBA + GAME_SAVE_REGION_SECTORS + GAME_SAVE_GPT_RESERVED_SECTORS)
    {
        return FAS_ERR_NOT_READY;
    }

    region_sectors = GAME_SAVE_REGION_SECTORS;

    status = fas_mount_region(GAME_SAVE_DEVICE_ID, GAME_SAVE_START_LBA, region_sectors);

    if (status == FAS_ERR_NOT_FOUND)
    {
        status = fas_format(GAME_SAVE_DEVICE_ID, GAME_SAVE_START_LBA, region_sectors);

        if (status != FAS_OK)
        {
            kprintf("GameSave: format failed: %s\n", fas_status_string(status));
            return status;
        }

        status = fas_mount_region(GAME_SAVE_DEVICE_ID, GAME_SAVE_START_LBA, region_sectors);
    }

    if (status != FAS_OK)
    {
        kprintf("GameSave: mount failed: %s\n", fas_status_string(status));
        return status;
    }

    g_game_save_volume_ready = true;

    g_game_save_ready = true;

    {
        uint32_t object_id = FAS_OBJECT_ID_INVALID;

        status = game_save_genesis_resolve(true, &object_id);

        if (status != FAS_OK)
            kprintf("GameSave: GenesisData unavailable: %s\n",
                    fas_status_string(status));
    }

    kprintf("GameSave: storage initialized\n");

    return FAS_OK;
}

void game_save_before_power_transition(void)
{
    if (g_game_save_transition_attempted)   return;

    g_game_save_transition_attempted = true;

    if (!g_game_save_ready)
    {
        kprintf("GameSave: skipped, storage unavailable\n");
        return;
    }

    (void)game_save_store();
}

FAS_Status game_save_shutdown(void)
{
    FAS_Status result = FAS_OK;
    FAS_Status status;
    FAS_DeviceInfo info;

    if (g_game_save_device_known)
    {
        status = fas_get_device_info(GAME_SAVE_DEVICE_ID, &info);

        if (status == FAS_OK && info.mounted)
        {
            status = fas_sync(GAME_SAVE_DEVICE_ID);
            if (status != FAS_OK)
                result = status;

            if (status == FAS_OK)
            {
                status = fas_unmount(GAME_SAVE_DEVICE_ID);
                if (status != FAS_OK)
                    result = status;
            }
        }
        else if (status != FAS_OK)
        {
            result = status;
        }

        if (result == FAS_OK)
        {
            status = fas_unregister_device(GAME_SAVE_DEVICE_ID);
            if (status != FAS_OK)
                result = status;
        }
    }

    memset(g_game_save_object_name, 0, sizeof(g_game_save_object_name));

    g_game_save_ready = false;
    g_game_save_volume_ready = false;
    g_game_save_device_known = false;
    g_game_save_object_id = FAS_OBJECT_ID_INVALID;
    g_game_save_genesis_object_id = FAS_OBJECT_ID_INVALID;
    g_game_save_snapshot_valid = false;
    g_game_save_snapshot_size = 0u;
    g_game_save_transition_attempted = false;

    return result;
}
