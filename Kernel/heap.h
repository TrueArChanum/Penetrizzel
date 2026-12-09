
// heap.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef HEAP_H
#define HEAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct
{
    size_t total_bytes;
    size_t allocated_bytes;
    size_t free_bytes;
} HeapStats;

bool kmem_get_stats(HeapStats *stats);

void kmem_init_dynamic(uintptr_t region_base, uintptr_t region_size);

void *kmalloc(size_t size);

void kmem_debug(void);

void *mem_alloc(size_t size, size_t alignment);
bool mem_free(void *ptr);

#endif
