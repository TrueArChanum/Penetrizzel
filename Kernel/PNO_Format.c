
// PNO_Format.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "PNO_Format.h"

#include <string.h>

#define PNO_OFF_HEADER_SIZE       4u
#define PNO_OFF_FORMAT_MAJOR      6u
#define PNO_OFF_FORMAT_MINOR      8u
#define PNO_OFF_ABI_MAJOR         10u
#define PNO_OFF_ABI_MINOR         12u
#define PNO_OFF_MACHINE           14u
#define PNO_OFF_FLAGS             16u
#define PNO_OFF_FILE_SIZE         20u
#define PNO_OFF_IMAGE_SIZE        24u
#define PNO_OFF_ENTRY_RVA         28u
#define PNO_OFF_BSS_RVA           32u
#define PNO_OFF_BSS_SIZE          36u
#define PNO_OFF_RELOC_OFFSET      40u
#define PNO_OFF_RELOC_COUNT       44u
#define PNO_OFF_IMPORT_OFFSET     48u
#define PNO_OFF_IMPORT_COUNT      52u
#define PNO_OFF_STACK_SIZE        56u
#define PNO_OFF_ARENA_SIZE        60u
#define PNO_OFF_CAPABILITIES_LO   64u
#define PNO_OFF_CAPABILITIES_HI   68u
#define PNO_OFF_CRC32             72u
#define PNO_OFF_SECTIONS          76u
#define PNO_OFF_RESERVED          124u

static bool pno_range_valid(uint64_t offset, uint64_t length, uint64_t total)
{
    return offset <= total && length <= total - offset;
}

static bool pno_ranges_overlap(uint64_t a, uint64_t a_size, uint64_t b, uint64_t b_size)
{
    if (a_size == 0u || b_size == 0u)
        return false;

    return a < b + b_size && b < a + a_size;
}

static bool pno_is_aligned(uint32_t value, uint32_t alignment)
{
    return alignment != 0u && (value & (alignment - 1u)) == 0u;
}

uint16_t PNO_ReadU16(const uint8_t *p)
{
    if (p == NULL)
        return 0u;

    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

uint32_t PNO_ReadU32(const uint8_t *p)
{
    if (p == NULL)
        return 0u;

    return (uint32_t)p[0]
    | ((uint32_t)p[1] << 8)
    | ((uint32_t)p[2] << 16)
    | ((uint32_t)p[3] << 24);
}

void PNO_WriteU16(uint8_t *p, uint16_t value)
{
    if (p == NULL)
        return;

    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

void PNO_WriteU32(uint8_t *p, uint32_t value)
{
    if (p == NULL)
        return;

    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

void PNO_DefaultValidationLimits(PNO_ValidationLimits *limits)
{
    if (limits == NULL)
        return;

    limits->max_file_size = 0u;
    limits->max_image_size = 0u;
    limits->max_stack_size = 0u;
    limits->max_arena_size = 0u;
    limits->supported_abi_major = PNO_ABI_MAJOR;
    limits->supported_abi_minor = PNO_ABI_MINOR;
}

uint32_t PNO_CRC32(const void *data, size_t length)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFu;
    size_t i;
    unsigned int bit;

    if (data == NULL && length != 0u)
        return 0u;

    for (i = 0u; i < length; ++i)
    {
        crc ^= bytes[i];

        for (bit = 0u; bit < 8u; ++bit)
        {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1u);
            crc = (crc >> 1) ^ (PNO_CRC32_POLYNOMIAL & mask);
        }
    }

    return ~crc;
}

uint32_t PNO_ComputeFileCRC32(const uint8_t *file, size_t file_size)
{
    uint32_t crc = 0xFFFFFFFFu;
    size_t i;
    unsigned int bit;

    if (file == NULL || file_size < PNO_HEADER_BYTES)
        return 0u;

    for (i = 0u; i < file_size; ++i)
    {
        uint8_t byte = (i >= PNO_CRC32_OFFSET &&
        i < PNO_CRC32_OFFSET + PNO_CRC32_BYTES) ? 0u : file[i];

        crc ^= byte;

        for (bit = 0u; bit < 8u; ++bit)
        {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1u);
            crc = (crc >> 1) ^ (PNO_CRC32_POLYNOMIAL & mask);
        }
    }

    return ~crc;
}

PNO_Status PNO_DecodeHeader(const uint8_t *file, size_t file_size, PNO_Header *header)
{
    uint32_t i;

    if (file == NULL || header == NULL)
        return PNO_ERR_INVALID_ARGUMENT;

    if (file_size < PNO_HEADER_BYTES)
        return PNO_ERR_TRUNCATED;

    if (file[0] != PNO_MAGIC_0 || file[1] != PNO_MAGIC_1 ||
        file[2] != PNO_MAGIC_2 || file[3] != PNO_MAGIC_3)
        return PNO_ERR_BAD_MAGIC;

    memset(header, 0, sizeof(*header));

    header->header_size = PNO_ReadU16(file + PNO_OFF_HEADER_SIZE);
    header->format_major = PNO_ReadU16(file + PNO_OFF_FORMAT_MAJOR);
    header->format_minor = PNO_ReadU16(file + PNO_OFF_FORMAT_MINOR);
    header->abi_major = PNO_ReadU16(file + PNO_OFF_ABI_MAJOR);
    header->abi_minor = PNO_ReadU16(file + PNO_OFF_ABI_MINOR);
    header->machine = PNO_ReadU16(file + PNO_OFF_MACHINE);
    header->flags = PNO_ReadU32(file + PNO_OFF_FLAGS);
    header->file_size = PNO_ReadU32(file + PNO_OFF_FILE_SIZE);
    header->image_size = PNO_ReadU32(file + PNO_OFF_IMAGE_SIZE);
    header->entry_rva = PNO_ReadU32(file + PNO_OFF_ENTRY_RVA);
    header->bss_rva = PNO_ReadU32(file + PNO_OFF_BSS_RVA);
    header->bss_size = PNO_ReadU32(file + PNO_OFF_BSS_SIZE);
    header->relocation_offset = PNO_ReadU32(file + PNO_OFF_RELOC_OFFSET);
    header->relocation_count = PNO_ReadU32(file + PNO_OFF_RELOC_COUNT);
    header->import_offset = PNO_ReadU32(file + PNO_OFF_IMPORT_OFFSET);
    header->import_count = PNO_ReadU32(file + PNO_OFF_IMPORT_COUNT);
    header->stack_size = PNO_ReadU32(file + PNO_OFF_STACK_SIZE);
    header->arena_size = PNO_ReadU32(file + PNO_OFF_ARENA_SIZE);
    header->capabilities_lo = PNO_ReadU32(file + PNO_OFF_CAPABILITIES_LO);
    header->capabilities_hi = PNO_ReadU32(file + PNO_OFF_CAPABILITIES_HI);
    header->crc32 = PNO_ReadU32(file + PNO_OFF_CRC32);

    for (i = 0u; i < PNO_SECTION_COUNT; ++i)
    {
        const uint8_t *p = file + PNO_OFF_SECTIONS + i * PNO_SECTION_RECORD_BYTES;

        header->sections[i].file_offset = PNO_ReadU32(p);
        header->sections[i].image_rva = PNO_ReadU32(p + 4u);
        header->sections[i].file_size = PNO_ReadU32(p + 8u);
        header->sections[i].memory_size = PNO_ReadU32(p + 12u);
    }

    return PNO_OK;
}

static PNO_Status pno_validate_table_range(
    uint32_t offset,
    uint32_t count,
    uint32_t record_size,
    uint32_t file_size)
{
    uint64_t bytes;

    if (count == 0u)
        return offset == 0u ? PNO_OK : PNO_ERR_RANGE;

    if (offset < PNO_HEADER_BYTES || (offset & 3u) != 0u)
        return PNO_ERR_BAD_ALIGNMENT;

    bytes = (uint64_t)count * record_size;

    if (!pno_range_valid(offset, bytes, file_size))
        return PNO_ERR_RANGE;

    return PNO_OK;
}

PNO_Status PNO_ValidateFile(
    const uint8_t *file,
    size_t file_size,
    const PNO_ValidationLimits *limits,
    PNO_Header *header)
{
    PNO_Header decoded;
    PNO_ValidationLimits defaults;
    uint64_t previous_image_end = 0u;
    uint32_t i;
    uint32_t j;
    uint32_t text_end;
    uint64_t metadata_offsets[2];
    uint64_t metadata_sizes[2];
    PNO_Status status;

    if (file == NULL || header == NULL)
        return PNO_ERR_INVALID_ARGUMENT;

    if (limits == NULL)
    {
        PNO_DefaultValidationLimits(&defaults);
        limits = &defaults;
    }

    status = PNO_DecodeHeader(file, file_size, &decoded);
    if (status != PNO_OK)
        return status;

    if (decoded.header_size != PNO_HEADER_BYTES)
        return PNO_ERR_UNSUPPORTED_FORMAT;

    if (decoded.format_major != PNO_FORMAT_MAJOR ||
        decoded.format_minor > PNO_FORMAT_MINOR)
        return PNO_ERR_UNSUPPORTED_FORMAT;

    if (decoded.abi_major != limits->supported_abi_major ||
        decoded.abi_minor > limits->supported_abi_minor)
        return PNO_ERR_UNSUPPORTED_ABI;

    if (decoded.machine != PNO_MACHINE_X86_32)
        return PNO_ERR_UNSUPPORTED_MACHINE;

    if (decoded.flags != PNO_FLAG_NONE)
        return PNO_ERR_UNSUPPORTED_FLAGS;

    if (PNO_ReadU32(file + PNO_OFF_RESERVED) != 0u)
        return PNO_ERR_UNSUPPORTED_FLAGS;

    if (decoded.file_size != file_size || decoded.file_size < PNO_HEADER_BYTES ||
        decoded.image_size == 0u)
        return PNO_ERR_BAD_SIZE;

    if ((limits->max_file_size != 0u && decoded.file_size > limits->max_file_size) ||
        (limits->max_image_size != 0u && decoded.image_size > limits->max_image_size) ||
        (limits->max_stack_size != 0u && decoded.stack_size > limits->max_stack_size) ||
        (limits->max_arena_size != 0u && decoded.arena_size > limits->max_arena_size))
        return PNO_ERR_LIMIT;

    status = pno_validate_table_range(
        decoded.relocation_offset,
        decoded.relocation_count,
        PNO_RELOCATION_RECORD_BYTES,
        decoded.file_size
    );
    if (status != PNO_OK)
        return status;

    status = pno_validate_table_range(
        decoded.import_offset,
        decoded.import_count,
        PNO_IMPORT_RECORD_BYTES,
        decoded.file_size
    );
    if (status != PNO_OK)
        return status;

    metadata_offsets[0] = decoded.relocation_offset;
    metadata_sizes[0] = (uint64_t)decoded.relocation_count * PNO_RELOCATION_RECORD_BYTES;
    metadata_offsets[1] = decoded.import_offset;
    metadata_sizes[1] = (uint64_t)decoded.import_count * PNO_IMPORT_RECORD_BYTES;

    if (pno_ranges_overlap(metadata_offsets[0], metadata_sizes[0],
        metadata_offsets[1], metadata_sizes[1]))
        return PNO_ERR_OVERLAP;

    for (i = 0u; i < PNO_SECTION_COUNT; ++i)
    {
        const PNO_Section *section = &decoded.sections[i];
        uint64_t image_end;

        if (section->file_size == 0u ||
            section->file_size != section->memory_size)
            return PNO_ERR_BAD_SIZE;

        if (!pno_is_aligned(section->file_offset, 16u) ||
            !pno_is_aligned(section->image_rva, 16u))
            return PNO_ERR_BAD_ALIGNMENT;

        if (section->file_offset < PNO_HEADER_BYTES ||
            !pno_range_valid(section->file_offset, section->file_size, decoded.file_size))
            return PNO_ERR_RANGE;

        if (!pno_range_valid(section->image_rva, section->memory_size, decoded.image_size))
            return PNO_ERR_RANGE;

        image_end = (uint64_t)section->image_rva + section->memory_size;

        if (i != 0u && section->image_rva < previous_image_end)
            return PNO_ERR_OVERLAP;

        previous_image_end = image_end;

        if (pno_ranges_overlap(section->file_offset, section->file_size,
            0u, PNO_HEADER_BYTES) ||
            pno_ranges_overlap(section->file_offset, section->file_size,
                               metadata_offsets[0], metadata_sizes[0]) ||
                               pno_ranges_overlap(section->file_offset, section->file_size,
                                                  metadata_offsets[1], metadata_sizes[1]))
            return PNO_ERR_OVERLAP;

        for (j = 0u; j < i; ++j)
        {
            const PNO_Section *previous = &decoded.sections[j];

            if (pno_ranges_overlap(section->file_offset, section->file_size,
                previous->file_offset, previous->file_size))
                return PNO_ERR_OVERLAP;
        }

        if (i == PNO_SECTION_TEXT &&
            !pno_range_valid(decoded.entry_rva, 1u, image_end))
            return PNO_ERR_BAD_ENTRY;
    }

    text_end = decoded.sections[PNO_SECTION_TEXT].image_rva +
    decoded.sections[PNO_SECTION_TEXT].memory_size;

    if (decoded.entry_rva < decoded.sections[PNO_SECTION_TEXT].image_rva ||
        decoded.entry_rva >= text_end)
        return PNO_ERR_BAD_ENTRY;

    if ((decoded.bss_size == 0u && decoded.bss_rva != 0u) ||
        (decoded.bss_size != 0u &&
        (!pno_is_aligned(decoded.bss_rva, 16u) ||
        decoded.bss_rva < previous_image_end ||
        !pno_range_valid(decoded.bss_rva, decoded.bss_size, decoded.image_size))))
        return PNO_ERR_BAD_BSS;

    if (decoded.bss_size != 0u &&
        (uint64_t)decoded.bss_rva + decoded.bss_size != decoded.image_size)
        return PNO_ERR_BAD_BSS;

    if (decoded.bss_size == 0u && previous_image_end != decoded.image_size)
        return PNO_ERR_BAD_SIZE;

    for (i = 0u; i < decoded.relocation_count; ++i)
    {
        PNO_Relocation relocation;

        status = PNO_DecodeRelocation(file, file_size, &decoded, i, &relocation);
        if (status != PNO_OK)
            return status;
    }

    for (i = 0u; i < decoded.import_count; ++i)
    {
        PNO_Import import_record;

        status = PNO_DecodeImport(file, file_size, &decoded, i, &import_record);
        if (status != PNO_OK)
            return status;

        for (j = 0u; j < i; ++j)
        {
            PNO_Import previous;

            status = PNO_DecodeImport(file, file_size, &decoded, j, &previous);
            if (status != PNO_OK)
                return status;

            if (previous.service_id == import_record.service_id)
                return PNO_ERR_BAD_IMPORT;
        }
    }

    if (PNO_ComputeFileCRC32(file, file_size) != decoded.crc32)
        return PNO_ERR_BAD_CRC;

    *header = decoded;
    return PNO_OK;
}

PNO_Status PNO_DecodeRelocation(
    const uint8_t *file,
    size_t file_size,
    const PNO_Header *header,
    uint32_t index,
    PNO_Relocation *relocation)
{
    const uint8_t *p;
    uint64_t offset;

    if (file == NULL || header == NULL || relocation == NULL)
        return PNO_ERR_INVALID_ARGUMENT;

    if (index >= header->relocation_count)
        return PNO_ERR_RANGE;

    offset = (uint64_t)header->relocation_offset +
    (uint64_t)index * PNO_RELOCATION_RECORD_BYTES;

    if (!pno_range_valid(offset, PNO_RELOCATION_RECORD_BYTES, file_size))
        return PNO_ERR_RANGE;

    p = file + (size_t)offset;
    relocation->target_rva = PNO_ReadU32(p);
    relocation->addend = (int32_t)PNO_ReadU32(p + 4u);
    relocation->symbol_index = PNO_ReadU16(p + 8u);
    relocation->type = PNO_ReadU16(p + 10u);

    if (relocation->symbol_index != PNO_RELOC_LOCAL_SYMBOL ||
        (relocation->type != PNO_RELOC_ABS32 &&
        relocation->type != PNO_RELOC_PC32) ||
        !pno_range_valid(relocation->target_rva, 4u, header->image_size))
        return PNO_ERR_BAD_RELOCATION;

    return PNO_OK;
}

PNO_Status PNO_DecodeImport(
    const uint8_t *file,
    size_t file_size,
    const PNO_Header *header,
    uint32_t index,
    PNO_Import *import_record)
{
    const uint8_t *p;
    uint64_t offset;

    if (file == NULL || header == NULL || import_record == NULL)
        return PNO_ERR_INVALID_ARGUMENT;

    if (index >= header->import_count)
        return PNO_ERR_RANGE;

    offset = (uint64_t)header->import_offset +
    (uint64_t)index * PNO_IMPORT_RECORD_BYTES;

    if (!pno_range_valid(offset, PNO_IMPORT_RECORD_BYTES, file_size))
        return PNO_ERR_RANGE;

    p = file + (size_t)offset;
    import_record->service_id = PNO_ReadU16(p);
    import_record->minimum_version = PNO_ReadU16(p + 2u);
    import_record->flags = PNO_ReadU32(p + 4u);

    if (import_record->service_id == 0u ||
        (import_record->flags & ~PNO_IMPORT_REQUIRED) != 0u)
        return PNO_ERR_BAD_IMPORT;

    return PNO_OK;
}

const char *PNO_StatusString(PNO_Status status)
{
    static const char *const names[] =
    {
        "OK",
        "invalid argument",
        "truncated file",
        "bad magic",
        "unsupported format",
        "unsupported ABI",
        "unsupported machine",
        "unsupported flags",
        "bad size",
        "bad alignment",
        "out of range",
        "overlapping regions",
        "bad entry point",
        "bad BSS",
        "bad relocation",
        "bad import",
        "bad CRC",
        "resource limit"
    };

    if ((uint32_t)status >= (uint32_t)(sizeof(names) / sizeof(names[0])))
        return "unknown PNO status";

    return names[(uint32_t)status];
}
