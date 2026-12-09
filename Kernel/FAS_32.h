
// FAS_32.h     Flat-Address Storage        defines the public runtime API.

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

// TODO might need something like that: sudo dd if=/dev/zero of=/dev/sda bs=1M count=256 status=progress conv=fsync to "clear" the USB-Stick beforehand.

/*
 * Flat-Address Storage public interface.
 *
 * Block callbacks operate on device-relative logical block addresses (LBAs),
 * not byte offsets. A successful callback must transfer every requested sector.
 * The caller owns callback context for the entire registration lifetime.
 * Calls are currently synchronous and must be serialized by the caller.
 * fas_format() is destructive; fas_mount() never formats automatically.
 * The current on-disk implementation validates the volume header only; object
 * operations remain scaffolding until catalog/allocation support is added.
 */

#ifndef FAS_32_H
#define FAS_32_H

#include <stdint.h>
#include <stdbool.h>

#define FAS_VERSION_MAJOR             0u
#define FAS_VERSION_MINOR             1u

#define FAS_NAME_MAX                  31u
#define FAS_MAX_DEVICES               8u
#define FAS_MAX_EXTENTS               16u
#define FAS_MAX_OBJECTS               256u

#define FAS_ALLOCATION_UNIT           4096u
#define FAS_DISK_FORMAT_MAJOR         1u
#define FAS_DISK_FORMAT_MINOR         0u
#define FAS_DEVICE_ID_INVALID         0xFFFFFFFFu
#define FAS_OBJECT_ID_INVALID         0u

#define FAS_FLAG_READ_ONLY            0x00000001u
#define FAS_FLAG_DIRTY                0x00000002u


typedef enum
{
    FAS_OK = 0,
    FAS_ERR_INVALID,
    FAS_ERR_NOT_READY,
    FAS_ERR_NOT_FOUND,
    FAS_ERR_EXISTS,
    FAS_ERR_NO_SPACE,
    FAS_ERR_TOO_FRAGMENTED,
    FAS_ERR_READ_ONLY,
    FAS_ERR_IO,
    FAS_ERR_CORRUPT,
    FAS_ERR_UNSUPPORTED,
    FAS_ERR_BUFFER_TOO_SMALL,
    FAS_ERR_BUSY,
    FAS_ERR_NO_DEVICE,
    FAS_ERR_NOT_MOUNTED,
    FAS_ERR_ALREADY_MOUNTED,
    FAS_ERR_NOT_IMPLEMENTED

} FAS_Status;

// typedef enum
// {
//     FAS_OBJECT_FREE = 0,
//     FAS_OBJECT_PREPARED,
//     FAS_OBJECT_VALID,
//     FAS_OBJECT_DELETED
//
// } FAS_ObjectState;
//
// typedef struct
// {
//     uint64_t start_unit;
//     uint64_t unit_count;
//
// } FAS_Extent;

typedef struct
{
    uint32_t object_id;
    char name[FAS_NAME_MAX + 1u];

    uint64_t size_bytes;
    uint64_t generation;

    uint32_t extent_count;
    uint32_t flags;

} FAS_ObjectInfo;

typedef struct
{
    uint32_t device_id;

    uint32_t sector_size;
    uint64_t sector_count;

    uint64_t capacity_bytes;

    uint64_t region_start_lba;
    uint64_t region_sector_count;

    uint32_t flags;

    bool present;
    bool writable;
    bool mounted;

} FAS_DeviceInfo;

// Return FAS_OK only after the full request completed successfully.
typedef FAS_Status (*FAS_ReadSectors)(
    void *context,
    uint64_t lba,
    uint32_t count,
    void *buffer
);

typedef FAS_Status (*FAS_WriteSectors)(
    void *context,
    uint64_t lba,
    uint32_t count,
    const void *buffer
);

typedef FAS_Status (*FAS_Flush)(
    void *context
);

typedef struct
{
    void *context;

    FAS_ReadSectors read;
    FAS_WriteSectors write;
    FAS_Flush flush;

    uint32_t sector_size;
    uint64_t sector_count;

    bool writable;

} FAS_BlockDevice;


/*
typedef struct
{
    bool registered;
    bool mounted;

    FAS_BlockDevice block;

    uint64_t region_start_lba;
    uint64_t region_sector_count;

    uint32_t flags;
    uint64_t generation;
} FAS_DeviceSlot;
*/

FAS_Status fas_init(void);

FAS_Status fas_register_device(
    const FAS_BlockDevice *device,
    uint32_t *device_id
);

FAS_Status fas_device_read_sectors(
    uint32_t device_id,
    uint64_t lba,
    uint32_t count,
    void *buffer
);

FAS_Status fas_device_write_sectors(
    uint32_t device_id,
    uint64_t lba,
    uint32_t count,
    const void *buffer
);

FAS_Status fas_device_flush(
    uint32_t device_id
);

FAS_Status fas_unregister_device(
    uint32_t device_id
);

FAS_Status fas_get_device_info(
    uint32_t device_id,
    FAS_DeviceInfo *info
);

// Destructive: initializes the bounded region [start_lba, start_lba+sector_count).
FAS_Status fas_format(
    uint32_t device_id,
    uint64_t start_lba,
    uint64_t sector_count
);

// Validates primary/backup superblocks; never initializes an unknown volume.
FAS_Status fas_mount(
    uint32_t device_id
);

FAS_Status fas_mount_at(
    uint32_t device_id,
    uint64_t start_lba
);

// Mount a previously formatted, explicitly bounded region.
FAS_Status fas_mount_region(uint32_t device_id, uint64_t start_lba, uint64_t sector_count);

FAS_Status fas_unmount(
    uint32_t device_id
);

FAS_Status fas_list(
    uint32_t device_id,
    FAS_ObjectInfo *objects,
    uint32_t capacity,
    uint32_t *count
);

FAS_Status fas_get_info(
    uint32_t device_id,
    const char *name,
    FAS_ObjectInfo *info
);

FAS_Status fas_create(
    uint32_t device_id,
    const char *name,
    uint64_t size_bytes,
    uint32_t *object_id
);

FAS_Status fas_read(
    uint32_t device_id,
    uint32_t object_id,
    uint64_t offset,
    uint64_t length,
    void *buffer
);

FAS_Status fas_write(
    uint32_t device_id,
    uint32_t object_id,
    uint64_t offset,
    uint64_t length,
    const void *buffer
);

FAS_Status fas_delete(
    uint32_t device_id,
    const char *name
);

FAS_Status fas_verify(
    uint32_t device_id,
    const char *name
);

FAS_Status fas_copy(
    uint32_t source_device,
    const char *source_name,
    uint32_t destination_device,
    const char *destination_name
);

FAS_Status fas_sync(
    uint32_t device_id
);

const char *fas_status_string(FAS_Status status);

#endif

