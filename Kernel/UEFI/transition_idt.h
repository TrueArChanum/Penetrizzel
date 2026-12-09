
// transition_idt.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef TRANSITION_IDT_H
#define TRANSITION_IDT_H

#include <stdint.h>

#define TRANSITION_IDT_ENTRIES 32

typedef struct __attribute__((packed))
{
    uint16_t OffsetLow;
    uint16_t Selector;
    uint8_t IST;
    uint8_t Attributes;
    uint16_t OffsetMiddle;
    uint32_t OffsetHigh;
    uint32_t Reserved;
} IDT_GATE64;

typedef struct __attribute__((packed))
{
    uint16_t OffsetLow;
    uint16_t Selector;
    uint8_t Reserved;
    uint8_t Attributes;
    uint16_t OffsetHigh;
} IDT_GATE32;

typedef struct __attribute__((packed))
{
    uint16_t Limit;
    uint64_t Base;
} IDTR64;

typedef struct __attribute__((packed))
{
    uint16_t Limit;
    uint32_t Base;
} IDTR32;

_Static_assert(sizeof(IDT_GATE64) == 16, "Invalid IDT_GATE64 size");
_Static_assert(sizeof(IDT_GATE32) == 8, "Invalid IDT_GATE32 size");
_Static_assert(sizeof(IDTR64) == 10, "Invalid IDTR64 size");
_Static_assert(sizeof(IDTR32) == 6, "Invalid IDTR32 size");

#endif
