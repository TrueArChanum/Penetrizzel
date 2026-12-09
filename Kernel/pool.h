
// pool.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef POOL_H
#define POOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define POOL_PAGE_SIZE  4096u       // 🫟 "puddle"
#define POOL_BASE       0x01400000u
#define POOL_SIZE       0x00400000u
#define POOL_MAX_PAGES  (POOL_SIZE / POOL_PAGE_SIZE)
#define POOL_ALIGNMENT  16u

typedef struct
{
    uintptr_t base;
    uintptr_t end;
    size_t total_pages;
    size_t free_pages;
    size_t allocated_pages;
    size_t peak_allocated_pages;
    size_t largest_free_run_pages;
    size_t free_bytes;
    size_t allocated_bytes;
    size_t peak_allocated_bytes;
    uint32_t allocation_failures;
    uint32_t invalid_frees;
} PoolStats;

bool pool_init(uintptr_t base, size_t size);
bool pool_init_default(void);

void *pool_alloc(size_t size);
bool pool_free(void *ptr);

void *pool_alloc_page(void);
bool pool_free_page(void *ptr);

bool pool_get_stats(PoolStats *stats);
void pool_debug(void);

#endif
