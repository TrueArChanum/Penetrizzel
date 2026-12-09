
// kprintf.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef KPRINTF_H
#define KPRINTF_H

#include <stdint.h>

void kprintf_hex64(uint64_t value);
void kprintf(const char *format, ...);

#endif
