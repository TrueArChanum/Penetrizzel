
// arena.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef ARENA_H
#define ARENA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct
{
    uint8_t *base;
    size_t capacity;
    size_t used;
    size_t allocation_count;
} Arena;

bool arena_init(Arena *arena, size_t capacity);
void *arena_alloc(Arena *arena, size_t size);
void *arena_alloc_aligned(Arena *arena, size_t size, size_t alignment);
void arena_reset(Arena *arena);
bool arena_destroy(Arena *arena);
size_t arena_get_free(const Arena *arena);
size_t arena_get_used(const Arena *arena);

#endif
