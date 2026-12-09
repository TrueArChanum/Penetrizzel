
// GOP_MTRR.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include <stdint.h>
#include <stdbool.h>

#include "GOP_MTRR.h"
#include "cpuid.h"

#define IA32_MTRRCAP       0x0FEu
#define IA32_MTRR_DEF_TYPE 0x2FFu
#define IA32_MTRR_PHYSBASE0 0x200u
#define IA32_MTRR_PHYSMASK0 0x201u

#define MTRRCAP_WC_SUPPORTED (1u << 10)

#define MTRR_DEF_ENABLE      (1u << 11)
#define MTRR_MASK_VALID      (1u << 11)

#define MTRR_TYPE_WC         1u

#define CR0_NW (1u << 29)
#define CR0_CD               (1u << 30)
#define MAX_VARIABLE_MTRRS   32u

#define MTRR_MIN_SIZE        4096ULL
#define MTRR_MIN_ADDRESS     0x100000ULL

typedef struct
{
    uint32_t index;
    uint64_t base;
    uint64_t mask;
    uint64_t saved_base;
    uint64_t saved_mask;
} GOP_MTRR_ENTRY;

static GOP_MTRR_ENTRY g_entries[MAX_VARIABLE_MTRRS];
static uint32_t g_entry_count = 0;

static uint64_t g_saved_def_type = 0;
static uint64_t g_phys_mask = 0;

static bool g_enabled = false;
static bool g_saved = false;
static bool g_existing_configuration = false;

static GOP_MTRR_STATUS g_status = GOP_MTRR_STATUS_OK;

GOP_MTRR_STATUS gop_mtrr_get_status(void)
{
    return g_status;
}

static inline uint64_t gop_read_msr(uint32_t msr)
{
    uint32_t lo, hi;

    __asm__ volatile (
        "rdmsr"
        : "=a"(lo), "=d"(hi)
        : "c"(msr)
    );

    return ((uint64_t)hi << 32) | lo;
}

//TODO separating detection from configuration:
#define MTRR_TYPE_UC 0u
#define MTRR_TYPE_WC 1u
#define MTRR_TYPE_WT 4u
#define MTRR_TYPE_WP 5u
#define MTRR_TYPE_WB 6u

static int gop_mtrr_find_covering(  //TODO unused.
    uint32_t count,
    uint64_t target_start,
    uint64_t target_end)
{
    for (uint32_t i = 0; i < count; ++i)
    {
        uint64_t base = gop_read_msr(IA32_MTRR_PHYSBASE0 + i * 2u);
        uint64_t mask = gop_read_msr(IA32_MTRR_PHYSMASK0 + i * 2u);

        if (!(mask & MTRR_MASK_VALID))
            continue;

        uint64_t address_mask = mask & g_phys_mask;
        uint64_t size = ((~address_mask) & g_phys_mask) + 0x1000ULL;
        uint64_t start = base & g_phys_mask;

        if (size < 0x1000ULL || (size & (size - 1ULL)))
            continue;

        if (start > UINT64_MAX - size)
            continue;

        uint64_t end = start + size;

        if (start <= target_start && end >= target_end)
            return (int)i;
    }

    return -1;
}
//TODO

static inline void gop_write_msr(uint32_t msr, uint64_t value)
{
    uint32_t lo = (uint32_t)value;
    uint32_t hi = (uint32_t)(value >> 32);

    __asm__ volatile (
        "wrmsr"
        :
        : "c"(msr), "a"(lo), "d"(hi)
        : "memory"
    );
}

static bool gop_mtrr_get_phys_mask(uint64_t *mask)
{
    uint32_t eax, ebx, ecx, edx;
    uint32_t phys_bits;

    cpuid(0x80000000u, &eax, &ebx, &ecx, &edx);

    if (eax < 0x80000008u)
        return false;

    cpuid(0x80000008u, &eax, &ebx, &ecx, &edx);

    phys_bits = eax & 0xFFu;

    if (phys_bits < 32u || phys_bits > 52u)
        return false;

    *mask = ((1ULL << phys_bits) - 1ULL) & ~0xFFFULL;

    return true;
}

static bool gop_mtrr_supported(uint32_t *count)
{
    uint32_t eax, ebx, ecx, edx;
    uint64_t cap;

    cpuid(0, &eax, &ebx, &ecx, &edx);

    if (eax < 1u)
        return false;

    cpuid(1, &eax, &ebx, &ecx, &edx);

    if ((edx & (1u << 12)) == 0)
        return false;

    cap = gop_read_msr(IA32_MTRRCAP);

    if ((cap & MTRRCAP_WC_SUPPORTED) == 0)
        return false;

    *count = (uint32_t)(cap & 0xFFu);

    if (*count == 0 || *count > MAX_VARIABLE_MTRRS)
        return false;

    return true;
}

static bool gop_mtrr_range_valid(
    uint64_t base,
    uint64_t size,
    uint64_t *end)
{
    if (size == 0)
        return false;

    if (base < MTRR_MIN_ADDRESS)
        return false;

    if (base > UINT64_MAX - size)
        return false;

    *end = base + size;

    if ((*end & 0xFFFULL) != 0)
        return false;

    if ((base & 0xFFFULL) != 0)
        return false;

    if (base > g_phys_mask)
        return false;

    if (*end > (g_phys_mask | 0xFFFULL) + 1ULL)
        return false;

    return true;
}

// TODO: I would not yet consider the existing MTRR implementation production-safe.
// In particular, the overlap checker currently rejects compatible existing ranges, and the MTRR transition should preserve the original register state even if verification fails.
// MTRR programming is privileged CPU configuration, not an ordinary framebuffer optimization.

static bool gop_mtrr_overlap(
    uint64_t a_start,
    uint64_t a_end,
    uint64_t b_start,
    uint64_t b_end)
{
    return a_start < b_end && b_start < a_end;
}

static GOP_MTRR_STATUS gop_mtrr_check_existing(
    uint32_t count,
    uint64_t target_start,
    uint64_t target_end)
{
    bool covered_by_uc = false;
    bool covered_by_wc = false;

    for (uint32_t i = 0; i < count; ++i)
    {
        uint64_t base = gop_read_msr(
            IA32_MTRR_PHYSBASE0 + i * 2u);

        uint64_t mask = gop_read_msr(
            IA32_MTRR_PHYSMASK0 + i * 2u);

        if (!(mask & MTRR_MASK_VALID))
            continue;

        uint64_t address_mask = mask & g_phys_mask;

        uint64_t size =
            ((~address_mask) & g_phys_mask) + MTRR_MIN_SIZE;

        uint64_t start = base & g_phys_mask;

        // Reject malformed MTRR ranges.
        if (size < MTRR_MIN_SIZE ||
            (size & (size - 1ULL)) != 0)
        {
            return GOP_MTRR_STATUS_OVERLAP;
        }

        if (start > UINT64_MAX - size)
            return GOP_MTRR_STATUS_OVERLAP;

        uint64_t end = start + size;

        if (!gop_mtrr_overlap(
                target_start,
                target_end,
                start,
                end))
        {
            continue;
        }

        uint32_t type = (uint32_t)(base & 0xFFu);

        // Existing UC completely covers the framebuffer.
        if (type == MTRR_TYPE_UC &&
            start <= target_start &&
            end >= target_end)
        {
            covered_by_uc = true;
            continue;
        }

        // Existing WC completely covers the framebuffer.
        if (type == MTRR_TYPE_WC &&
            start <= target_start &&
            end >= target_end)
        {
            covered_by_wc = true;
            continue;
        }

        // Partial overlap or incompatible range.
        return GOP_MTRR_STATUS_OVERLAP;
    }

    if (covered_by_uc)
        return GOP_MTRR_STATUS_ALREADY_UC;

    if (covered_by_wc)
        return GOP_MTRR_STATUS_ALREADY_WC;

    return GOP_MTRR_STATUS_OK;
}

static bool gop_mtrr_build_entries(
    uint64_t base,
    uint64_t size,
    uint32_t max_entries)
{
    uint64_t remaining = size;
    uint64_t address = base;

    g_entry_count = 0;

    while (remaining != 0)
    {
        uint64_t chunk = MTRR_MIN_SIZE;

        while (chunk <= (remaining >> 1))
        {
            uint64_t next = chunk << 1;

            if ((address & (next - 1ULL)) != 0)
                break;

            chunk = next;
        }

        if (g_entry_count >= max_entries)
            return false;

        GOP_MTRR_ENTRY *entry = &g_entries[g_entry_count];

        entry->index = 0;
        entry->base = (address & g_phys_mask) | MTRR_TYPE_WC;
        entry->mask =
            ((~(chunk - 1ULL)) & g_phys_mask) |
            MTRR_MASK_VALID;

        ++g_entry_count;

        address += chunk;
        remaining -= chunk;
    }

    return g_entry_count != 0;
}

static bool gop_mtrr_find_slots(uint32_t count)
{
    uint32_t found = 0;

    for (uint32_t i = 0; i < count && found < g_entry_count; ++i)
    {
        uint64_t mask = gop_read_msr(
            IA32_MTRR_PHYSMASK0 + i * 2u);

        if ((mask & MTRR_MASK_VALID) == 0)
        {
            g_entries[found].index = i;
            ++found;
        }
    }

    return found == g_entry_count;
}

static void gop_mtrr_apply(bool restore)
{
    uint32_t old_cr0;
    uint32_t flags;
    uint64_t def_type = restore ? g_saved_def_type :
                                  gop_read_msr(IA32_MTRR_DEF_TYPE);

    __asm__ volatile (
        "mov %%cr0, %0"
        : "=r"(old_cr0)
        :
        : "memory"
    );

    __asm__ volatile (
        "pushfl\n\t"
        "popl %0\n\t"
        "cli\n\t"
        : "=r"(flags)
        :
        : "memory"
    );

    uint32_t new_cr0 = (old_cr0 | CR0_CD) & ~CR0_NW;

    __asm__ volatile (
        "mov %0, %%cr0"
        :
        : "r"(new_cr0)
        : "memory"
    );

    __asm__ volatile ("wbinvd" ::: "memory");

    gop_write_msr(
        IA32_MTRR_DEF_TYPE,
        def_type & ~(uint64_t)MTRR_DEF_ENABLE);

    __asm__ volatile ("wbinvd" ::: "memory");

    for (uint32_t i = 0; i < g_entry_count; ++i)
    {
        uint32_t index = g_entries[i].index;

        uint64_t base = restore ? g_entries[i].saved_base : g_entries[i].base;
        uint64_t mask = restore ? g_entries[i].saved_mask : g_entries[i].mask;

        gop_write_msr(
            IA32_MTRR_PHYSBASE0 + index * 2u,
            base);

        gop_write_msr(
            IA32_MTRR_PHYSMASK0 + index * 2u,
            mask);
    }

    gop_write_msr(IA32_MTRR_DEF_TYPE, def_type);

    __asm__ volatile ("wbinvd" ::: "memory");

    __asm__ volatile (
        "mov %0, %%cr0\n\t"
        "pushl %1\n\t"
        "popfl\n\t"
        :
        : "r"(old_cr0), "r"(flags)
        : "memory", "cc"
    );
}

bool gop_mtrr_init(uint64_t framebuffer_address, uint64_t framebuffer_size)
{
    if (g_enabled)
    {
        g_status = GOP_MTRR_STATUS_OK;
        return true;
    }

    if (g_saved)
    {
        g_status = GOP_MTRR_STATUS_VERIFY_FAILED;
        return false;
    }

    g_status = GOP_MTRR_STATUS_UNSUPPORTED;

    uint32_t count;

    if (!gop_mtrr_supported(&count))
        return false;

    //DE-BUG: Inspect MTRR hardware capabilities
    // uint64_t cap = gop_read_msr(IA32_MTRRCAP);
    // uint64_t def = gop_read_msr(IA32_MTRR_DEF_TYPE);
    //
    // kprintf("MTRRCAP: %08x:%08x\n",
    //         (uint32_t)(cap >> 32), (uint32_t)cap);
    //
    // kprintf("MTRR DEF TYPE: %08x:%08x\n",
    //         (uint32_t)(def >> 32), (uint32_t)def);
    //
    // kprintf("MTRR DEFAULT TYPE: %u\n",
    //         (uint32_t)(def & 0xFF));
    //
    // kprintf("MTRR ENABLED: %u\n",
    //         (uint32_t)((def >> 11) & 1));
    //
    // kprintf("MTRR VARIABLE COUNT: %u\n", count);
    //DE-BUG:

    // Continue normal initialization

    g_status = GOP_MTRR_STATUS_NO_PHYS_BITS;

    if (!gop_mtrr_get_phys_mask(&g_phys_mask))
        return false;

    g_status = GOP_MTRR_STATUS_INVALID_RANGE;

    if (framebuffer_size == 0)
        return false;

    if (framebuffer_address > UINT64_MAX - framebuffer_size)
        return false;

    uint64_t original_end = framebuffer_address + framebuffer_size;
    uint64_t target_start = framebuffer_address & ~0xFFFULL;

    if (original_end > UINT64_MAX - 0xFFFULL)
        return false;

    uint64_t target_end = (original_end + 0xFFFULL) & ~0xFFFULL;

    if (target_end <= target_start)
        return false;

    uint64_t target_size = target_end - target_start;
    uint64_t checked_end;

    if (!gop_mtrr_range_valid(target_start, target_size, &checked_end))
        return false;

    g_status = GOP_MTRR_STATUS_MTRR_DISABLED;

    uint64_t def_type = gop_read_msr(IA32_MTRR_DEF_TYPE);

    if ((def_type & MTRR_DEF_ENABLE) == 0)
        return false;



    GOP_MTRR_STATUS existing_status =
    gop_mtrr_check_existing(
        count,
        target_start,
        checked_end
    );

    switch (existing_status)
    {
        case GOP_MTRR_STATUS_ALREADY_WC:
        {
            // Firmware already configured WC.
            // Reuse it; do not touch any MTRR registers.

            g_existing_configuration = true;
            g_status = GOP_MTRR_STATUS_ALREADY_WC;

            return true;
        }

        case GOP_MTRR_STATUS_ALREADY_UC:
        {
            // Firmware configured UC.
            // Usable, but not optimal for framebuffer performance.

            g_existing_configuration = true;
            g_status = GOP_MTRR_STATUS_ALREADY_UC;

            return true;
        }

        case GOP_MTRR_STATUS_OK:
            break;

        default:
            g_status = existing_status;
            return false;
    }

    g_status = GOP_MTRR_STATUS_TOO_MANY_RANGES;

    if (!gop_mtrr_build_entries(target_start, target_size, count))
        return false;

    g_status = GOP_MTRR_STATUS_NO_SLOTS;

    if (!gop_mtrr_find_slots(count))
        return false;

    g_saved_def_type = def_type;

    for (uint32_t i = 0; i < g_entry_count; ++i)
    {
        uint32_t index = g_entries[i].index;

        g_entries[i].saved_base =
            gop_read_msr(IA32_MTRR_PHYSBASE0 + index * 2u);

        g_entries[i].saved_mask =
            gop_read_msr(IA32_MTRR_PHYSMASK0 + index * 2u);
    }

    g_saved = true;

    g_status = GOP_MTRR_STATUS_VERIFY_FAILED;

    gop_mtrr_apply(false);

    bool verified = true;

    for (uint32_t i = 0; i < g_entry_count; ++i)
    {
        uint32_t index = g_entries[i].index;

        uint64_t base =
            gop_read_msr(IA32_MTRR_PHYSBASE0 + index * 2u);

        uint64_t mask =
            gop_read_msr(IA32_MTRR_PHYSMASK0 + index * 2u);

        if (base != g_entries[i].base || mask != g_entries[i].mask)
        {
            verified = false;
            break;
        }
    }

    if (!verified)
    {
        gop_mtrr_restore();
        g_status = GOP_MTRR_STATUS_VERIFY_FAILED;
        return false;
    }

    g_enabled = true;
    g_status = GOP_MTRR_STATUS_OK;

    return true;
}

bool gop_mtrr_is_enabled(void)
{
    return g_enabled || g_existing_configuration;
}

bool gop_mtrr_restore(void)
{
    if (g_existing_configuration)
    {
        // We did not modify firmware MTRRs.
        // Therefore there is nothing to restore.

        g_existing_configuration = false;
        return true;
    }

    if (!g_saved)
        return false;

    gop_mtrr_apply(true);

    bool verified = true;

    for (uint32_t i = 0; i < g_entry_count; ++i)
    {
        uint32_t index = g_entries[i].index;

        uint64_t base = gop_read_msr(
            IA32_MTRR_PHYSBASE0 + index * 2u);

        uint64_t mask = gop_read_msr(
            IA32_MTRR_PHYSMASK0 + index * 2u);

        if (base != g_entries[i].saved_base || mask != g_entries[i].saved_mask)
        {
            verified = false;
            break;
        }
    }

    if (gop_read_msr(IA32_MTRR_DEF_TYPE) != g_saved_def_type)
        verified = false;

    if (!verified)
        return false;

    g_enabled = false;
    g_saved = false;
    g_entry_count = 0;

    return true;
}
