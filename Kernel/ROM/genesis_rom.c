
// genesis_rom.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

//BEGIN ROM manager

#include "genesis_rom.h"

#include <string.h>
#include <stdint.h>

#include "RAM_map.h"
#include "kernel_ram_alias.h"
#include "ROM.h"

#define CLOWN_ROM_MAX_BYTES RAM_ROM_MAX_SIZE
#define CLOWN_ROM_MAX_WORDS (CLOWN_ROM_MAX_BYTES / 2u)

static const size_t rom_size_words = (size_t)(ROM_FILE_SIZE_BYTES / 2u);

static uint16_t *genesis_rom_get_buffer(void)
{
    return (uint16_t *)(uintptr_t)RAM_ROM_BASE;
}

static size_t genesis_rom_get_word_count(void)
{
    return (size_t)rom_size_words;
}

bool clown_rom_address_valid(uint32_t address)
{
    size_t rom_words = genesis_rom_get_word_count();

    if (rom_words == 0u || rom_words > CLOWN_ROM_MAX_WORDS)
        return false;

    if ((address & 1u) != 0u)
        return false;

    if ((size_t)address >= rom_words * sizeof(uint16_t))
        return false;

    return true;
}

bool clown_rom_read_word(uint32_t address, uint16_t *value)
{
    if (value == NULL)
        return false;

    if (!clown_rom_address_valid(address))
        return false;

    *value = genesis_rom_get_buffer()[address >> 1];

    return true;
}

bool clown_rom_write_word(uint32_t address, uint16_t value)
{
    if (!clown_rom_address_valid(address))
        return false;

    genesis_rom_get_buffer()[address >> 1] = value;

    return true;
}

static void clown_rom_restore_original(void)
{
    size_t rom_words = genesis_rom_get_word_count();

    if (rom_words == 0u || rom_words > CLOWN_ROM_MAX_WORDS)
        return;

    memcpy(
        (void *)(uintptr_t)RAM_ROM_BASE,
           (const void *)(uintptr_t)RAM_ROM_BACKUP_BASE,
           rom_words * sizeof(uint16_t)
    );

    for (size_t i = 0; i < rom_words; ++i)
    {
        uint8_t *bytes = (uint8_t *)(uintptr_t)RAM_ROM_BASE;

        uint8_t high = bytes[i * 2u];
        uint8_t low = bytes[i * 2u + 1u];

        genesis_rom_get_buffer()[i] =
        ((uint16_t)high << 8) | low;
    }
}

bool clown_rom_reset(void)
{
    clown_rom_restore_original();
    return true;
}

size_t clown_rom_get_size_words(void)
{
    return rom_size_words;
}

//END ROM manager
