
// DMA.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

/*
The highest-risk areas:
TODO
DCBAA entry count / allocation size.
Correct interpretation of PAGESIZE.
Context sizes and context indexing.
Event Ring segmentation and ERST construction.
Physical-vs-virtual addresses in every controller-visible pointer.
Command Ring Link TRB and cycle handling.
EP0 ring Link TRB/cycle handling.
Endpoint-context dequeue pointers.
Scratchpad count multiplication/validation.
DMA lifetime across your KERNEL_RESET path.

*/

#include "DMA.h"
#include "RAM_map.h"

#define DMA_POOL_BASE RAM_DMA_BASE      // 0x01000000u = 16 MiB.
#define DMA_POOL_SIZE RAM_DMA_SIZE      // 0x00400000u =  4 MiB
#define DMA_MAX_ALLOCATION RAM_DMA_SIZE

static uint32_t dma_next;
static uint32_t dma_free_bytes;
static bool dma_initialized;

static bool dma_align_up(
    uint32_t value,
    uint32_t alignment,
    uint32_t *result
)
{
    uint32_t mask;
    uint32_t aligned;

    if (result == 0)
        return false;

    if (alignment == 0)
        alignment = 1;

    if ((alignment & (alignment - 1u)) != 0)
        return false;

    mask = alignment - 1u;

    if (value > UINT32_MAX - mask)
        return false;

    aligned = (value + mask) & ~mask;

    if (aligned < value)
        return false;

    *result = aligned;

    return true;
}

bool dma_init(void)
{
    uint32_t pool_end;

    if (DMA_POOL_SIZE == 0)
        return false;

    if (DMA_POOL_BASE > UINT32_MAX - DMA_POOL_SIZE)
        return false;

    pool_end = DMA_POOL_BASE + DMA_POOL_SIZE;

    if (pool_end < DMA_POOL_BASE)
        return false;

    dma_next = DMA_POOL_BASE;
    dma_free_bytes = DMA_POOL_SIZE;
    dma_initialized = true;

    return true;
}

bool dma_alloc(
    uint32_t size,
    uint32_t alignment,
    DMA_BUFFER *buffer
)
{
    uint32_t aligned;
    uint32_t padding;
    uint32_t consumed;
    uint32_t new_next;
    uint32_t pool_end;

    if (buffer == 0)
        return false;

    buffer->address = 0;
    buffer->physical = 0;
    buffer->size = 0;

    if (!dma_initialized)
        return false;

    if (size == 0)
        return false;

    if (size > DMA_MAX_ALLOCATION)
        return false;

    if (alignment == 0)
        alignment = 1;

    if ((alignment & (alignment - 1u)) != 0)
        return false;

    if (!dma_align_up(
        dma_next,
        alignment,
        &aligned))
    {
        return false;
    }

    if (aligned < dma_next)
        return false;

    padding = aligned - dma_next;

    if (padding > dma_free_bytes)
        return false;

    if (size > dma_free_bytes - padding)
        return false;

    consumed = padding + size;

    if (aligned > UINT32_MAX - size)
        return false;

    new_next = aligned + size;

    if (new_next < aligned)
        return false;

    if (DMA_POOL_BASE > UINT32_MAX - DMA_POOL_SIZE)
        return false;

    pool_end = DMA_POOL_BASE + DMA_POOL_SIZE;

    if (new_next > pool_end)
        return false;

    buffer->address =
    (void *)(uintptr_t)aligned;

    buffer->physical =
    aligned;

    buffer->size =
    size;

    dma_next =
    new_next;

    dma_free_bytes -=
    consumed;

    return true;
}

// TODO descriptor DMA allocation leaks
// reusable descriptor buffer per device.
// For example, allocate a fixed 64-byte EP0 descriptor buffer once when the device is created.
uint32_t dma_get_free(void)
{
    if (!dma_initialized)
        return 0;

    return dma_free_bytes;
}

