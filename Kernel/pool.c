
// pool.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <limits.h>

#include "pool.h"
#include "kprintf.h"

#define POOL_ALIGN_UP(v, a) (((v) + ((a) - 1u)) & ~((a) - 1u))
#define POOL_BLOCK_MAGIC 0x504F4F4Cu
#define POOL_BLOCK_FREE  1u
#define POOL_BLOCK_USED  2u
#define POOL_MIN_PAYLOAD POOL_ALIGNMENT

typedef struct PoolBlock PoolBlock;

struct PoolBlock
{
    size_t size;
    size_t prev_size;
    uint32_t magic;
    uint32_t flags;
    PoolBlock *prev_free;
    PoolBlock *next_free;
};

#define POOL_HEADER_SIZE POOL_ALIGN_UP(sizeof(PoolBlock), POOL_ALIGNMENT)
#define POOL_MIN_BLOCK_SIZE (POOL_HEADER_SIZE + POOL_MIN_PAYLOAD)

static uintptr_t g_pool_base;
static uintptr_t g_pool_end;
static size_t g_pool_total_pages;
static size_t g_pool_free_bytes;
static size_t g_pool_allocated_bytes;
static size_t g_pool_peak_allocated_bytes;
static size_t g_pool_peak_allocated_pages;
static uint32_t g_pool_allocation_failures;
static uint32_t g_pool_invalid_frees;
static bool g_pool_initialized;
static PoolBlock *g_pool_free_list;

static size_t pool_align_size(size_t size)
{
    if (size > SIZE_MAX - (POOL_ALIGNMENT - 1u))
        return 0u;

    return (size_t)POOL_ALIGN_UP(size, POOL_ALIGNMENT);
}

static PoolBlock *pool_next_block(PoolBlock *block)
{
    uintptr_t next = (uintptr_t)block + block->size;

    if (next >= g_pool_end)
        return NULL;

    return (PoolBlock *)next;
}

static PoolBlock *pool_prev_block(PoolBlock *block)
{
    if (block->prev_size == 0u)
        return NULL;

    if (block->prev_size > (uintptr_t)block - g_pool_base)
        return NULL;

    return (PoolBlock *)((uintptr_t)block - block->prev_size);
}

static void pool_remove_free(PoolBlock *block)
{
    if (block->prev_free != NULL)
        block->prev_free->next_free = block->next_free;
    else
        g_pool_free_list = block->next_free;

    if (block->next_free != NULL)
        block->next_free->prev_free = block->prev_free;

    block->prev_free = NULL;
    block->next_free = NULL;
}

static void pool_insert_free(PoolBlock *block)
{
    block->flags = POOL_BLOCK_FREE;
    block->prev_free = NULL;
    block->next_free = g_pool_free_list;

    if (g_pool_free_list != NULL)
        g_pool_free_list->prev_free = block;

    g_pool_free_list = block;
}

static bool pool_block_valid(const PoolBlock *block)
{
    uintptr_t address = (uintptr_t)block;

    if (address < g_pool_base ||
        address > g_pool_end - POOL_HEADER_SIZE)
        return false;

    if ((address % POOL_ALIGNMENT) != 0u)
        return false;

    if (block->magic != POOL_BLOCK_MAGIC)
        return false;

    if (block->size < POOL_MIN_BLOCK_SIZE ||
        (block->size % POOL_ALIGNMENT) != 0u)
        return false;

    if (block->size > g_pool_end - address)
        return false;

    return block->flags == POOL_BLOCK_FREE ||
           block->flags == POOL_BLOCK_USED;
}

bool pool_init(uintptr_t base, size_t size)
{
    uintptr_t end;
    uintptr_t aligned_base;
    size_t skipped;
    size_t usable;
    PoolBlock *first;

    if (size == 0u || size > (size_t)POOL_SIZE)
        return false;

    if ((uintptr_t)size > UINTPTR_MAX - base)
        return false;

    end = base + (uintptr_t)size;

    if (base > UINTPTR_MAX - (POOL_ALIGNMENT - 1u))
        return false;

    aligned_base = (uintptr_t)POOL_ALIGN_UP(base, POOL_ALIGNMENT);
    skipped = (size_t)(aligned_base - base);

    if (end <= aligned_base || (size_t)(end - aligned_base) < POOL_MIN_BLOCK_SIZE)
        return false;

    usable = (size_t)(end - aligned_base);
    usable &= ~(size_t)(POOL_ALIGNMENT - 1u);

    if (usable < POOL_MIN_BLOCK_SIZE)
        return false;

    g_pool_initialized = false;
    g_pool_base = aligned_base;
    g_pool_end = aligned_base + usable;
    g_pool_total_pages = usable / POOL_PAGE_SIZE;
    g_pool_free_bytes = usable - POOL_HEADER_SIZE;
    g_pool_allocated_bytes = 0u;
    g_pool_peak_allocated_bytes = 0u;
    g_pool_peak_allocated_pages = 0u;
    g_pool_allocation_failures = 0u;
    g_pool_invalid_frees = 0u;

    first = (PoolBlock *)g_pool_base;
    first->size = usable;
    first->prev_size = 0u;
    first->magic = POOL_BLOCK_MAGIC;
    first->flags = POOL_BLOCK_FREE;
    first->prev_free = NULL;
    first->next_free = NULL;

    g_pool_free_list = first;
    g_pool_initialized = true;

    (void)skipped;
    return true;
}

bool pool_init_default(void)
{
    return pool_init((uintptr_t)POOL_BASE, (size_t)POOL_SIZE);
}

void *pool_alloc(size_t size)
{
    size_t payload;
    size_t required;
    PoolBlock *block;

    if (!g_pool_initialized || size == 0u)
        return NULL;

    payload = pool_align_size(size);

    if (payload == 0u || payload > SIZE_MAX - POOL_HEADER_SIZE)
        goto allocation_failed;

    required = POOL_HEADER_SIZE + payload;

    for (block = g_pool_free_list; block != NULL; block = block->next_free)
    {
        PoolBlock *next;
        size_t remainder;

        if (!pool_block_valid(block) || block->flags != POOL_BLOCK_FREE)
        {
            g_pool_initialized = false;
            kprintf("POOL: free-list corruption\n");
            return NULL;
        }

        if (block->size < required)
            continue;

        pool_remove_free(block);
        remainder = block->size - required;

        if (remainder >= POOL_MIN_BLOCK_SIZE)
        {
            PoolBlock *split = (PoolBlock *)((uintptr_t)block + required);

            split->size = remainder;
            split->prev_size = required;
            split->magic = POOL_BLOCK_MAGIC;
            split->flags = POOL_BLOCK_FREE;
            split->prev_free = NULL;
            split->next_free = NULL;

            block->size = required;
            next = pool_next_block(split);

            if (next != NULL)
                next->prev_size = remainder;

            pool_insert_free(split);
        }
        else
        {
            next = pool_next_block(block);

            if (next != NULL)
                next->prev_size = block->size;
        }

        block->flags = POOL_BLOCK_USED;
        block->prev_free = NULL;
        block->next_free = NULL;

        g_pool_free_bytes -= block->size - POOL_HEADER_SIZE;
        g_pool_allocated_bytes += block->size - POOL_HEADER_SIZE;

        if (g_pool_allocated_bytes > g_pool_peak_allocated_bytes)
            g_pool_peak_allocated_bytes = g_pool_allocated_bytes;

        {
            size_t pages = (g_pool_allocated_bytes + POOL_PAGE_SIZE - 1u) / POOL_PAGE_SIZE;

            if (pages > g_pool_peak_allocated_pages)
                g_pool_peak_allocated_pages = pages;
        }

        return (void *)((uintptr_t)block + POOL_HEADER_SIZE);
    }

allocation_failed:
    ++g_pool_allocation_failures;
    return NULL;
}

static PoolBlock *pool_find_allocation(void *ptr)
{
    uintptr_t target = (uintptr_t)ptr;
    uintptr_t current = g_pool_base;
    size_t previous_size = 0u;

    if (target < g_pool_base + POOL_HEADER_SIZE || target >= g_pool_end)
        return NULL;

    while (current < g_pool_end)
    {
        PoolBlock *block = (PoolBlock *)current;

        if (!pool_block_valid(block))
            return NULL;

        if (block->prev_size != previous_size)
            return NULL;

        if (current + POOL_HEADER_SIZE == target)
            return block->flags == POOL_BLOCK_USED ? block : NULL;

        previous_size = block->size;
        current += block->size;
    }

    return NULL;
}

bool pool_free(void *ptr)
{
    PoolBlock *block;
    PoolBlock *next;
    PoolBlock *prev;
    size_t released;

    if (ptr == NULL)
        return true;

    if (!g_pool_initialized)
        return false;

    block = pool_find_allocation(ptr);

    if (block == NULL)
    {
        ++g_pool_invalid_frees;
        return false;
    }

    released = block->size - POOL_HEADER_SIZE;

    if (g_pool_allocated_bytes < released)
    {
        g_pool_initialized = false;
        kprintf("POOL: allocation accounting corruption\n");
        return false;
    }

    g_pool_allocated_bytes -= released;
    g_pool_free_bytes += released;
    block->flags = POOL_BLOCK_FREE;
    block->prev_free = NULL;
    block->next_free = NULL;

    next = pool_next_block(block);

    if (next != NULL)
    {
        if (!pool_block_valid(next))
        {
            g_pool_initialized = false;
            kprintf("POOL: adjacent block corruption\n");
            return false;
        }

        if (next->flags == POOL_BLOCK_FREE)
        {
            pool_remove_free(next);
            block->size += next->size;

            next = pool_next_block(block);

            if (next != NULL)
                next->prev_size = block->size;
        }
    }

    prev = pool_prev_block(block);

    if (prev != NULL)
    {
        if (!pool_block_valid(prev))
        {
            g_pool_initialized = false;
            kprintf("POOL: previous block corruption\n");
            return false;
        }

        if (prev->flags == POOL_BLOCK_FREE)
        {
            pool_remove_free(prev);
            prev->size += block->size;
            block = prev;

            next = pool_next_block(block);

            if (next != NULL)
                next->prev_size = block->size;
        }
    }

    pool_insert_free(block);
    return true;
}

bool pool_get_stats(PoolStats *stats)
{
    uintptr_t current;
    size_t allocated = 0u;
    size_t free_bytes = 0u;
    size_t largest_run = 0u;
    size_t current_run = 0u;

    if (stats == NULL || !g_pool_initialized)
        return false;

    current = g_pool_base;

    while (current < g_pool_end)
    {
        PoolBlock *block = (PoolBlock *)current;

        if (!pool_block_valid(block))
            return false;

        if (block->flags == POOL_BLOCK_FREE)
        {
            free_bytes += block->size - POOL_HEADER_SIZE;
            current_run += block->size;

            if (current_run > largest_run)
                largest_run = current_run;
        }
        else
        {
            allocated += block->size - POOL_HEADER_SIZE;
            current_run = 0u;
        }

        current += block->size;
    }

    stats->base = g_pool_base;
    stats->end = g_pool_end;
    stats->total_pages = g_pool_total_pages;
    stats->free_bytes = free_bytes;
    stats->allocated_bytes = allocated;
    stats->free_pages = free_bytes / POOL_PAGE_SIZE;
    stats->allocated_pages = allocated / POOL_PAGE_SIZE;
    stats->peak_allocated_pages = g_pool_peak_allocated_pages;
    stats->peak_allocated_bytes = g_pool_peak_allocated_bytes;
    stats->largest_free_run_pages = largest_run / POOL_PAGE_SIZE;
    stats->allocation_failures = g_pool_allocation_failures;
    stats->invalid_frees = g_pool_invalid_frees;

    return true;
}

void *pool_alloc_page(void)
{
    size_t total;
    PoolBlock *block;

    if (!g_pool_initialized)
        return NULL;

    if (POOL_PAGE_SIZE > SIZE_MAX - POOL_HEADER_SIZE)
        goto allocation_failed;

    total = POOL_PAGE_SIZE + POOL_HEADER_SIZE;

    for (block = g_pool_free_list; block != NULL; block = block->next_free)
    {
        uintptr_t block_start;
        uintptr_t payload;
        uintptr_t aligned;
        uintptr_t header;
        size_t original_size;
        size_t original_prev_size;
        size_t prefix;
        size_t required;
        size_t suffix;
        PoolBlock *after;

        if (!pool_block_valid(block) || block->flags != POOL_BLOCK_FREE)
        {
            g_pool_initialized = false;
            kprintf("POOL: free-list corruption\n");
            return NULL;
        }

        block_start = (uintptr_t)block;
        original_size = block->size;
        original_prev_size = block->prev_size;

        if (original_size > g_pool_end - block_start)
        {
            g_pool_initialized = false;
            kprintf("POOL: block boundary corruption\n");
            return NULL;
        }

        if (block_start > UINTPTR_MAX - POOL_HEADER_SIZE)
            continue;

        payload = block_start + POOL_HEADER_SIZE;

        if (payload > UINTPTR_MAX - (POOL_PAGE_SIZE - 1u))
            continue;

        aligned = (payload + POOL_PAGE_SIZE - 1u) & ~((uintptr_t)POOL_PAGE_SIZE - 1u);

        if (aligned < POOL_HEADER_SIZE)
            continue;

        header = aligned - POOL_HEADER_SIZE;
        prefix = (size_t)(header - block_start);

        if (prefix != 0u && prefix < POOL_MIN_BLOCK_SIZE)
        {
            if (aligned > UINTPTR_MAX - POOL_PAGE_SIZE)
                continue;

            aligned += POOL_PAGE_SIZE;
            header = aligned - POOL_HEADER_SIZE;
            prefix = (size_t)(header - block_start);
        }

        if (prefix > original_size || total > original_size - prefix)
            continue;

        required = total;
        suffix = original_size - prefix - required;

        if (suffix != 0u && suffix < POOL_MIN_BLOCK_SIZE)
        {
            required += suffix;
            suffix = 0u;
        }

        pool_remove_free(block);

        if (prefix != 0u)
        {
            block->size = prefix;
            block->prev_size = original_prev_size;
            block->magic = POOL_BLOCK_MAGIC;
            block->flags = POOL_BLOCK_FREE;
            block->prev_free = NULL;
            block->next_free = NULL;

            pool_insert_free(block);

            block = (PoolBlock *)header;
            block->prev_size = prefix;
        }
        else
        {
            block->prev_size = original_prev_size;
        }

        block->size = required;
        block->magic = POOL_BLOCK_MAGIC;
        block->flags = POOL_BLOCK_USED;
        block->prev_free = NULL;
        block->next_free = NULL;

        if (suffix != 0u)
        {
            PoolBlock *split = (PoolBlock *)(header + required);

            split->size = suffix;
            split->prev_size = required;
            split->magic = POOL_BLOCK_MAGIC;
            split->flags = POOL_BLOCK_FREE;
            split->prev_free = NULL;
            split->next_free = NULL;

            pool_insert_free(split);
            after = pool_next_block(split);

            if (after != NULL)
                after->prev_size = suffix;
        }
        else
        {
            after = pool_next_block(block);

            if (after != NULL)
                after->prev_size = required;
        }

        if (g_pool_free_bytes < required - POOL_HEADER_SIZE)
        {
            g_pool_initialized = false;
            kprintf("POOL: allocation accounting corruption\n");
            return NULL;
        }

        g_pool_free_bytes -= required - POOL_HEADER_SIZE;
        g_pool_allocated_bytes += required - POOL_HEADER_SIZE;

        if (g_pool_allocated_bytes > g_pool_peak_allocated_bytes)
            g_pool_peak_allocated_bytes = g_pool_allocated_bytes;

        {
            size_t pages = (g_pool_allocated_bytes + POOL_PAGE_SIZE - 1u) / POOL_PAGE_SIZE;

            if (pages > g_pool_peak_allocated_pages)
                g_pool_peak_allocated_pages = pages;
        }

        return (void *)aligned;
    }

allocation_failed:
    ++g_pool_allocation_failures;
    return NULL;
}

// Page-aligned payload; free with pool_free_page().
bool pool_free_page(void *ptr)
{
    if (ptr == NULL)
        return true;

    if (((uintptr_t)ptr & (POOL_PAGE_SIZE - 1u)) != 0u)
    {
        if (g_pool_initialized)
            ++g_pool_invalid_frees;

        return false;
    }

    return pool_free(ptr);
}

void pool_debug(void)
{
    PoolStats stats;

    if (!pool_get_stats(&stats))
    {
        kprintf("POOL: NOT INITIALIZED OR CORRUPT\n");
        return;
    }

    kprintf("\nPOOL DEBUG\n");
    kprintf("  Start:               0x%08X\n", (uint32_t)stats.base);
    kprintf("  End:                 0x%08X\n", (uint32_t)stats.end);
    kprintf("  Total pages:         %u\n", (uint32_t)stats.total_pages);
    kprintf("  Allocated bytes:     %u\n", (uint32_t)stats.allocated_bytes);
    kprintf("  Free bytes:          %u\n", (uint32_t)stats.free_bytes);
    kprintf("  Peak allocated:      %u bytes\n", (uint32_t)stats.peak_allocated_bytes);
    kprintf("  Largest free run:    %u pages\n", (uint32_t)stats.largest_free_run_pages);
    kprintf("  Allocation failures: %u\n", stats.allocation_failures);
    kprintf("  Invalid frees:       %u\n", stats.invalid_frees);
    kprintf("\n");
}

/*
TODO
Fix the pool's free-byte accounting
Your allocator's splitting and coalescing strategy is sensible, but g_pool_free_bytes is currently inconsistent with the actual free blocks.

In pool_alloc(), you have:


c
g_pool_free_bytes -= block->size - POOL_HEADER_SIZE;
That does not account correctly for the header consumed when splitting a free block. In pool_free(), adding only released also misses header space recovered during coalescing.

Recommended fix: define g_pool_free_bytes as the sum of the payload capacities of all free blocks, then recalculate it by walking the block chain after each successful allocation or free. This is straightforward and less error-prone than maintaining subtle header adjustments.


c
static size_t pool_recalculate_free_bytes(void)
{
    uintptr_t current = g_pool_base;
    size_t total = 0u;

    while (current < g_pool_end)
    {
        PoolBlock *block = (PoolBlock *)current;

        if (!pool_block_valid(block))
            return 0u;  // Treat this as corruption in production code.

            if (block->flags == POOL_BLOCK_FREE)
                total += block->size - POOL_HEADER_SIZE;

        current += block->size;
    }

    return total;
}
Call this after a successful allocation or completed free/coalescing operation. For a production kernel, it is better to return an explicit error on corruption rather than silently treating the result as zero.

Also, g_pool_allocated_bytes currently counts allocated payload capacity, not necessarily the number of bytes originally requested. Document that distinction in PoolStats.
*/
