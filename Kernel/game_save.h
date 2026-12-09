
// game_save.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef GAME_SAVE_H
#define GAME_SAVE_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "FAS_32.h"
#include "PNO_ABI.h"

#define GAME_SAVE_DEVICE_ID             0u          // WARNING: hardcoded block device registered as ID 0
#define GAME_SAVE_START_LBA             133120ull   //  65 MiB
#define GAME_SAVE_REGION_SECTORS        20480ull
#define GAME_SAVE_OBJECT_BYTES          4096u
#define GAME_SAVE_GPT_RESERVED_SECTORS  34ull        // for UEFI & FAT32: explicitly exclude the backup GPT area.

//BEGIN Genesis SRAM Data
#define GAME_SAVE_GENESIS_OBJECT_NAME   "GenesisData"
#define GAME_SAVE_GENESIS_MAX_BYTES     65536u      // assumes the embedded ClownMDEmu build's SRAM requirement fits within 64 KiB; usually its like ~16 KiB.
#define GAME_SAVE_GENESIS_HEADER_BYTES  16u         // 65536 "payload" + 16 bytes Header = 65552
#define GAME_SAVE_GENESIS_OBJECT_BYTES  (GAME_SAVE_GENESIS_HEADER_BYTES + GAME_SAVE_GENESIS_MAX_BYTES)
#define GAME_SAVE_GENESIS_MAGIC         0x47454E53u
#define GAME_SAVE_GENESIS_VERSION       1u

typedef struct
{
    uint32_t magic;
    uint32_t version;
    uint32_t payload_size;
    uint32_t checksum;

} GameSaveGenesisHeader;
//END Genesis SRAM Data

//BEGIN Hyperwurm Data
typedef bool (PNO_ABI_CALL *GameSaveExportFn)(void *context, uint8_t *payload, uint32_t capacity, uint32_t *payload_size);
typedef bool (PNO_ABI_CALL *GameSaveImportFn)(void *context, const uint8_t *payload, uint32_t payload_size);

typedef struct
{
    const char *object_name;
    uint32_t max_payload_size;
    void *context;
    GameSaveExportFn export_data;
    GameSaveImportFn import_data;

} GameSaveProvider;
//END Hyperwurm Data

FAS_Status game_save_init(void);
bool game_save_register_provider(const GameSaveProvider *provider);
bool game_save_unregister_provider(void);
bool game_save_load(void);
bool game_save_store(void);
void game_save_before_power_transition(void);
FAS_Status game_save_shutdown(void);

FAS_Status game_save_genesis_load(void *buffer, size_t capacity, size_t *bytes_read);
FAS_Status game_save_genesis_store(const void *buffer, size_t size);

#endif
