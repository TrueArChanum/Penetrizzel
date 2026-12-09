
// memmap.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef MEMMAP_H
#define MEMMAP_H

#include <stdint.h>
#include <stdbool.h>

bool memmap_is_usable(uintptr_t base, uintptr_t size);

void memmap_debug_dump(void);

#endif

