
// PNO_Format.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef PNO_FORMAT_H
#define PNO_FORMAT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PNO_FORMAT_MAJOR                 1u
#define PNO_FORMAT_MINOR                 0u
#define PNO_ABI_MAJOR                    1u
#define PNO_ABI_MINOR                    0u
#define PNO_MACHINE_X86_32               1u

#define PNO_HEADER_BYTES                 128u
#define PNO_SECTION_COUNT                3u
#define PNO_SECTION_RECORD_BYTES         16u
#define PNO_RELOCATION_RECORD_BYTES      12u
#define PNO_IMPORT_RECORD_BYTES          8u

#define PNO_MAGIC_0                      0x50u  // P
#define PNO_MAGIC_1                      0x4Eu  // N
#define PNO_MAGIC_2                      0x4Fu  // O
#define PNO_MAGIC_3                      0x31u  // 1

#define PNO_CRC32_POLYNOMIAL             0xEDB88320u
#define PNO_CRC32_OFFSET                 72u
#define PNO_CRC32_BYTES                  4u

#define PNO_RELOC_ABS32                  1u
#define PNO_RELOC_PC32                   2u
#define PNO_RELOC_LOCAL_SYMBOL           0xFFFFu

#define PNO_FLAG_NONE                    0u
#define PNO_IMPORT_REQUIRED              0x00000001u

#define PNO_SECTION_TEXT                 0u
#define PNO_SECTION_RODATA               1u
#define PNO_SECTION_DATA                 2u

typedef enum
{
    PNO_OK = 0,
    PNO_ERR_INVALID_ARGUMENT,
    PNO_ERR_TRUNCATED,
    PNO_ERR_BAD_MAGIC,
    PNO_ERR_UNSUPPORTED_FORMAT,
    PNO_ERR_UNSUPPORTED_ABI,
    PNO_ERR_UNSUPPORTED_MACHINE,
    PNO_ERR_UNSUPPORTED_FLAGS,
    PNO_ERR_BAD_SIZE,
    PNO_ERR_BAD_ALIGNMENT,
    PNO_ERR_RANGE,
    PNO_ERR_OVERLAP,
    PNO_ERR_BAD_ENTRY,
    PNO_ERR_BAD_BSS,
    PNO_ERR_BAD_RELOCATION,
    PNO_ERR_BAD_IMPORT,
    PNO_ERR_BAD_CRC,
    PNO_ERR_LIMIT
} PNO_Status;

typedef struct
{
    uint32_t file_offset;
    uint32_t image_rva;
    uint32_t file_size;
    uint32_t memory_size;
} PNO_Section;

typedef struct
{
    uint16_t header_size;
    uint16_t format_major;
    uint16_t format_minor;
    uint16_t abi_major;
    uint16_t abi_minor;
    uint16_t machine;
    uint32_t flags;
    uint32_t file_size;
    uint32_t image_size;
    uint32_t entry_rva;
    uint32_t bss_rva;
    uint32_t bss_size;
    uint32_t relocation_offset;
    uint32_t relocation_count;
    uint32_t import_offset;
    uint32_t import_count;
    uint32_t stack_size;
    uint32_t arena_size;
    uint32_t capabilities_lo;
    uint32_t capabilities_hi;
    uint32_t crc32;
    PNO_Section sections[PNO_SECTION_COUNT];
} PNO_Header;

typedef struct
{
    uint32_t target_rva;
    int32_t addend;
    uint16_t symbol_index;
    uint16_t type;
} PNO_Relocation;

typedef struct
{
    uint16_t service_id;
    uint16_t minimum_version;
    uint32_t flags;
} PNO_Import;

typedef struct
{
    uint32_t max_file_size;
    uint32_t max_image_size;
    uint32_t max_stack_size;
    uint32_t max_arena_size;
    uint16_t supported_abi_major;
    uint16_t supported_abi_minor;
} PNO_ValidationLimits;

void PNO_DefaultValidationLimits(PNO_ValidationLimits *limits);
uint16_t PNO_ReadU16(const uint8_t *p);
uint32_t PNO_ReadU32(const uint8_t *p);
void PNO_WriteU16(uint8_t *p, uint16_t value);
void PNO_WriteU32(uint8_t *p, uint32_t value);

uint32_t PNO_CRC32(const void *data, size_t length);
uint32_t PNO_ComputeFileCRC32(const uint8_t *file, size_t file_size);

PNO_Status PNO_DecodeHeader(
    const uint8_t *file,
    size_t file_size,
    PNO_Header *header
);

PNO_Status PNO_ValidateFile(
    const uint8_t *file,
    size_t file_size,
    const PNO_ValidationLimits *limits,
    PNO_Header *header
);

PNO_Status PNO_DecodeRelocation(
    const uint8_t *file,
    size_t file_size,
    const PNO_Header *header,
    uint32_t index,
    PNO_Relocation *relocation
);

PNO_Status PNO_DecodeImport(
    const uint8_t *file,
    size_t file_size,
    const PNO_Header *header,
    uint32_t index,
    PNO_Import *import_record
);

const char *PNO_StatusString(PNO_Status status);

#endif
