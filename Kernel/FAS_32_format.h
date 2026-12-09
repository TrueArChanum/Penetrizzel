
// FAS_32_format.h      defines the disk representation

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef FAS_32_FORMAT_H
#define FAS_32_FORMAT_H

/*
 * FAS-32 on-disk format definitions.
 *
 * All integer fields on disk are little-endian.
 * Never write native C structures directly to disk.
 *
 * The currently implemented volume layout is:
 *
 *   Region-relative sector 0: primary superblock
 *   Region-relative sectors 1..N-2: reserved for future metadata
 *   Region-relative sector N-1: backup superblock
 *
 * Catalog, checkpoint, and journal definitions below describe a future
 * metadata extension; they are not yet implemented by FAS_32.c.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Format version */
#define FAS32_FORMAT_MAJOR               1u
#define FAS32_FORMAT_MINOR               0u

#define FAS32_MAGIC                      "FAS32VOL"
#define FAS32_MAGIC_BYTES                8u

#define FAS32_CHECKPOINT_MAGIC           "FAS32CKP"
#define FAS32_JOURNAL_MAGIC              "FAS32JNL"

/* Device constraints */
#define FAS32_MIN_SECTOR_SIZE            512u
#define FAS32_MAX_SECTOR_SIZE            4096u
#define FAS32_ALLOCATION_BYTES           4096u

/* Superblock: compatible with the existing FAS_32.c */
#define FAS32_SUPERBLOCK_BYTES           64u
#define FAS32_SB_MAGIC_OFFSET            0u
#define FAS32_SB_MAJOR_OFFSET            8u
#define FAS32_SB_MINOR_OFFSET            12u
#define FAS32_SB_HEADER_BYTES_OFFSET     16u
#define FAS32_SB_SECTOR_SIZE_OFFSET      20u
#define FAS32_SB_ALLOCATION_BYTES_OFFSET 24u
#define FAS32_SB_FLAGS_OFFSET            28u
#define FAS32_SB_START_LBA_OFFSET        32u
#define FAS32_SB_SECTOR_COUNT_OFFSET     40u
#define FAS32_SB_GENERATION_OFFSET       48u
#define FAS32_SB_CRC_OFFSET              56u
#define FAS32_SB_CRC_BYTES               4u

/* Region-relative sector positions */
#define FAS32_SUPERBLOCK_LBA             0u
#define FAS32_CHECKPOINT_A_LBA           1u
#define FAS32_CHECKPOINT_B_LBA           2u
#define FAS32_JOURNAL_LBA                3u
#define FAS32_JOURNAL_SECTORS            128u

/* Catalog */
#define FAS32_CATALOG_ENTRIES            256u
#define FAS32_MAX_EXTENTS                16u
#define FAS32_NAME_BYTES                 32u

#define FAS32_OBJECT_RECORD_BYTES        320u
#define FAS32_EXTENT_RECORD_BYTES        16u

#define FAS32_OBJECT_ID_OFFSET           0u
#define FAS32_OBJECT_NAME_OFFSET         4u
#define FAS32_OBJECT_STATE_OFFSET        36u
#define FAS32_OBJECT_FLAGS_OFFSET        40u
#define FAS32_OBJECT_SIZE_OFFSET         44u
#define FAS32_OBJECT_GENERATION_OFFSET   52u
#define FAS32_OBJECT_EXTENT_COUNT_OFFSET 60u
#define FAS32_OBJECT_EXTENTS_OFFSET      64u

/* Object states */
#define FAS32_OBJECT_FREE                0u
#define FAS32_OBJECT_PREPARED             1u
#define FAS32_OBJECT_VALID                2u
#define FAS32_OBJECT_DELETED              3u

/* Journal and checkpoint */
#define FAS32_JOURNAL_RECORD_MAGIC       0x4A523332u
#define FAS32_JOURNAL_COMMIT_MAGIC       0x4A433332u
#define FAS32_JOURNAL_MAX_RECORDS        32u
#define FAS32_CHECKPOINT_HEADER_BYTES    32u
#define FAS32_JOURNAL_HEADER_BYTES       32u
#define FAS32_CRC32_POLYNOMIAL           0xEDB88320u

/*
 * Decoded representation of the existing 64-byte superblock.
 * This is a runtime structure, NOT an on-disk structure.
 */
typedef struct
{
    uint32_t format_major;
    uint32_t format_minor;
    uint32_t sector_size;
    uint32_t allocation_bytes;
    uint32_t flags;

    uint64_t region_start_lba;
    uint64_t region_sector_count;
    uint64_t generation;
} FAS32_SuperblockInfo;

/* Little-endian serialization */
static inline void fas32_put_u32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static inline void fas32_put_u64(uint8_t *p, uint64_t value)
{
    fas32_put_u32(p, (uint32_t)value);
    fas32_put_u32(p + 4, (uint32_t)(value >> 32));
}

static inline uint32_t fas32_get_u32(const uint8_t *p)
{
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static inline uint64_t fas32_get_u64(const uint8_t *p)
{
    return (uint64_t)fas32_get_u32(p)
         | ((uint64_t)fas32_get_u32(p + 4) << 32);
}

/* Format validation and CRC */
uint32_t fas32_crc32(const void *data, size_t length);

bool fas32_valid_sector_size(uint32_t sector_size);
bool fas32_valid_name(const char *name);

bool fas32_validate_object_record(
    const uint8_t record[FAS32_OBJECT_RECORD_BYTES]
);

/*
 * Initialize an entire sector-sized buffer and serialize the superblock.
 * buffer_size must be at least sector_size.
 */
bool fas32_encode_superblock(
    uint8_t *buffer,
    size_t buffer_size,
    const FAS32_SuperblockInfo *info
);

/*
 * Validate a serialized superblock and decode its fields.
 * expected_start/count are the caller's explicitly selected region.
 */
bool fas32_decode_superblock(
    const uint8_t *buffer,
    size_t buffer_size,
    uint32_t expected_sector_size,
    uint64_t expected_start,
    uint64_t expected_count,
    FAS32_SuperblockInfo *info
);

#endif /* FAS_32_FORMAT_H */
