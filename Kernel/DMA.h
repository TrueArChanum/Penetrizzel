
// DMA.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef DMA_H
#define DMA_H

#include <stdint.h>
#include <stdbool.h>

// NOTE: assuming all DMA addresses are 32-bit. Cause 32-bit OS.
typedef struct
{
    void *address;
    uint32_t physical;
    uint32_t size;
} DMA_BUFFER;

bool dma_init(void);

bool dma_alloc(
    uint32_t size,
    uint32_t alignment,
    DMA_BUFFER *buffer
);

uint32_t dma_get_free(void);

#endif
