
// heap.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include <stdint.h>
#include <stddef.h>

#include "heap.h"
#include "kprintf.h"
#include "pool.h"

// Kernel linker symbol.
// Provided by linker script.
extern uint8_t kernel_end;

// heap lives inside the memory region supplied to kmem_init_dynamic() as arena/bump allocator.
// Individual allocations are never freed. The kernel currently performs a complete subsystem reinitialization on KERNEL_RESET.
#define HEAP_ALIGNMENT 16u
#define ALIGN_UP(value, alignment) (((value) + ((alignment) - 1u)) & ~((alignment) - 1u))


static uintptr_t g_heap_start = 0;
static uintptr_t g_heap_end   = 0;
static uintptr_t g_heap_ptr   = 0;


void kmem_init_dynamic(uintptr_t region_base, uintptr_t region_size)
{
    // End of the memory region available to the heap.
    uintptr_t region_end = region_base + region_size;
    uintptr_t heap       = region_base;

    // Keep the heap after the kernel image. kernel_end is provided by the linker script and represents the first address after the loaded kernel image.
    // Leave one page of separation between the kernel image and the heap.
    uintptr_t kernel_end_addr = (uintptr_t)&kernel_end;

    if (heap < kernel_end_addr) heap = kernel_end_addr + 0x1000u;

    // Ensure the first heap address satisfies the allocator's alignment requirement.
    heap = ALIGN_UP(heap, HEAP_ALIGNMENT);

    if (heap >= region_end)
    {
        g_heap_start = 0;
        g_heap_ptr   = 0;
        g_heap_end   = 0;

        return;
    }

    // Initialize the arena. This also resets g_heap_ptr on every KERNEL_RESET.
    g_heap_start = heap;
    g_heap_ptr   = heap;
    g_heap_end   = region_end;
}


void *kmalloc(size_t size)
{
    if (size == 0)  return NULL;

    // 16-byte aligned for SIMD/SSE data.
    size = ALIGN_UP(size, HEAP_ALIGNMENT);

    // WARNING: The heap must have been initialized before kmalloc() is used.
    if (g_heap_ptr == 0 || g_heap_end == 0 || g_heap_ptr > g_heap_end)  return NULL;


    // Check the remaining space without performing (g_heap_ptr + size), avoiding integer overflow.
    if (size > (g_heap_end - g_heap_ptr))
    {
        kprintf("HEAP: OUT OF MEMORY (%u bytes requested, %u bytes free)\n", (uint32_t)size, (uint32_t)(g_heap_end - g_heap_ptr));
        return NULL;
    }

    uintptr_t ptr = g_heap_ptr;

    g_heap_ptr += size;

    return (void *)ptr;
}

bool kmem_get_stats(HeapStats *stats)
{
    if (stats == NULL)
        return false;

    if (g_heap_start == 0 ||
        g_heap_end == 0 ||
        g_heap_ptr < g_heap_start ||
        g_heap_ptr > g_heap_end)
    {
        return false;
    }

    stats->total_bytes     = g_heap_end - g_heap_start;
    stats->allocated_bytes = g_heap_ptr - g_heap_start;
    stats->free_bytes      = g_heap_end - g_heap_ptr;

    return true;
}

void kmem_debug(void)
{

    if (g_heap_start == 0 || g_heap_end == 0)
    {
        kprintf("HEAP: NOT INITIALIZED\n");
        return;
    }

    uintptr_t allocated = g_heap_ptr - g_heap_start;
    uintptr_t remaining = g_heap_end - g_heap_ptr;
    uintptr_t total = g_heap_end - g_heap_start;

    uint32_t percent = 0;

    if (total != 0)
    {
        percent = (uint32_t)((allocated * 100u) / total);
    }

    kprintf("\n");
    kprintf("HEAP DEBUG\n");
    kprintf("  Start:     0x%08X\n", (uint32_t)g_heap_start);
    kprintf("  Current:   0x%08X\n", (uint32_t)g_heap_ptr);
    kprintf("  End:       0x%08X\n", (uint32_t)g_heap_end);
    kprintf("  Size:      %u bytes\n", (uint32_t)total);
    kprintf("  Allocated: %u bytes\n", (uint32_t)allocated);
    kprintf("  Free:      %u bytes\n", (uint32_t)remaining);
    kprintf("  Used:      %u%%\n", percent);
    kprintf("\n");
}

/*
NOTE:

ROM copy:
6,291,456 bytes

ToyMachine:
1,132,212 bytes

Audio buffer:
16,384 bytes

Framebuffer:
76,800 bytes

Console + other allocations:
~38,000+ bytes

--------------------------------
≈ 7.55 MiB total

*/


#define MEM_ALLOC_MAGIC 0x4D454D31u
#define MEM_ALLOC_MIN_ALIGNMENT 16u
#define MEM_ALLOC_MAX_ALIGNMENT 4096u

typedef struct
{
    void *pool_pointer;
    uint32_t magic;
} MemAllocHeader;

void *mem_alloc(size_t size, size_t alignment)
{
    uintptr_t raw;
    uintptr_t aligned;
    size_t total;
    void *pool_pointer;
    MemAllocHeader *header;

    if (size == 0u)
        return NULL;

    if (alignment < MEM_ALLOC_MIN_ALIGNMENT)
        alignment = MEM_ALLOC_MIN_ALIGNMENT;

    if ((alignment & (alignment - 1u)) != 0u || alignment > MEM_ALLOC_MAX_ALIGNMENT)
        return NULL;

    if (size > SIZE_MAX - sizeof(MemAllocHeader) - (alignment - 1u))
        return NULL;

    total = size + sizeof(MemAllocHeader) + alignment - 1u;
    pool_pointer = pool_alloc(total);
    if (pool_pointer == NULL)
        return NULL;

    raw = (uintptr_t)pool_pointer + sizeof(MemAllocHeader);
    aligned = (raw + alignment - 1u) & ~((uintptr_t)alignment - 1u);
    header = (MemAllocHeader *)(aligned - sizeof(MemAllocHeader));
    header->pool_pointer = pool_pointer;
    header->magic = MEM_ALLOC_MAGIC;

    return (void *)aligned;
}

bool mem_free(void *ptr)
{
    MemAllocHeader *header;
    void *pool_pointer;

    if (ptr == NULL)
        return true;

    header = (MemAllocHeader *)((uintptr_t)ptr - sizeof(MemAllocHeader));
    if (header->magic != MEM_ALLOC_MAGIC || header->pool_pointer == NULL)
        return false;

    pool_pointer = header->pool_pointer;
    header->magic = 0u;
    header->pool_pointer = NULL;

    return pool_free(pool_pointer);
}
