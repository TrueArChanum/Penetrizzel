
// genesis_rom.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef GENESIS_ROM_H
#define GENESIS_ROM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

//BEGIN ROM manager API

bool clown_rom_address_valid(uint32_t address);
bool clown_rom_read_word(uint32_t address, uint16_t *value);
bool clown_rom_write_word(uint32_t address, uint16_t value);
bool clown_rom_reset(void);

size_t clown_rom_get_size_words(void);

//END ROM manager API



#endif
