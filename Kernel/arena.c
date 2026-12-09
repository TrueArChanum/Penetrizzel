
// arena.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "arena.h"
#include "pool.h"

#define ARENA_DEFAULT_ALIGNMENT 16u

static bool arena_is_power_of_two(size_t value)
{
    return value != 0u && (value & (value - 1u)) == 0u;
}

bool arena_init(Arena *arena, size_t capacity)
{
    void *memory;

    if (arena == NULL || capacity == 0u)
        return false;

    arena->base = NULL;
    arena->capacity = 0u;
    arena->used = 0u;
    arena->allocation_count = 0u;

    memory = pool_alloc(capacity);

    if (memory == NULL)
        return false;

    arena->base = (uint8_t *)memory;
    arena->capacity = capacity;

    return true;
}

void *arena_alloc_aligned(Arena *arena, size_t size, size_t alignment)
{
    uintptr_t current;
    uintptr_t aligned;
    size_t padding;
    size_t remaining;

    if (arena == NULL || arena->base == NULL || size == 0u)
        return NULL;

    if (!arena_is_power_of_two(alignment))
        return NULL;

    current = (uintptr_t)arena->base + arena->used;

    if (current > UINTPTR_MAX - (alignment - 1u))
        return NULL;

    aligned = (current + alignment - 1u) & ~((uintptr_t)alignment - 1u);
    padding = (size_t)(aligned - current);

    if (arena->used > arena->capacity)
        return NULL;

    remaining = arena->capacity - arena->used;

    if (padding > remaining)
        return NULL;

    remaining -= padding;

    if (size > remaining)
        return NULL;

    arena->used += padding + size;
    arena->allocation_count++;

    return (void *)aligned;
}

void *arena_alloc(Arena *arena, size_t size)
{
    return arena_alloc_aligned(arena, size, ARENA_DEFAULT_ALIGNMENT);
}

void arena_reset(Arena *arena)
{
    if (arena == NULL || arena->base == NULL)
        return;

    arena->used = 0u;
    arena->allocation_count = 0u;
}

bool arena_destroy(Arena *arena)
{
    bool result;

    if (arena == NULL)
        return false;

    if (arena->base == NULL)
    {
        arena->capacity = 0u;
        arena->used = 0u;
        arena->allocation_count = 0u;
        return true;
    }

    result = pool_free(arena->base);

    if (!result)
        return false;

    arena->base = NULL;
    arena->capacity = 0u;
    arena->used = 0u;
    arena->allocation_count = 0u;

    return true;
}

size_t arena_get_free(const Arena *arena)
{
    if (arena == NULL || arena->base == NULL || arena->used > arena->capacity)
        return 0u;

    return arena->capacity - arena->used;
}

size_t arena_get_used(const Arena *arena)
{
    if (arena == NULL || arena->base == NULL)
        return 0u;

    return arena->used;
}
