
// VGA_MTRR.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include <stdint.h>
#include <stdbool.h>

#include "VGA_MTRR.h"
#include "cpuid.h"

// IA32 MSRs
#define IA32_MTRRCAP            0x0FEu
#define IA32_MTRR_DEF_TYPE      0x2FFu
#define IA32_MTRR_FIX16K_A0000  0x259u

// IA32_MTRRCAP bits
#define MTRRCAP_FIXED_SUPPORTED (1u << 8)
#define MTRRCAP_WC_SUPPORTED    (1u << 10)

// IA32_MTRR_DEF_TYPE bits
#define MTRR_DEF_ENABLE         (1u << 11)
#define MTRR_FIXED_ENABLE       (1u << 10)

// CR0 bits
#define CR0_NW                  (1u << 29)
#define CR0_CD                  (1u << 30)

// MTRR memory types
#define MTRR_TYPE_UC            0u
#define MTRR_TYPE_WC            1u

/*
 * Each byte of IA32_MTRR_FIX16K_A0000 controls a 16 KiB region.
 *
 * Bytes 0..3: 0xA0000-0xAFFFF
 * Bytes 4..7: 0xB0000-0xBFFFF
 *
 * Change only the first four bytes to WC.
 * Preserve the remaining four bytes.
 */

#define VGA_WC_FIRST_64K        0x01010101ull

static bool g_vga_mtrr_enabled = false;
static bool g_vga_mtrr_saved = false;

static uint64_t g_saved_fixed_a0000;
static uint64_t g_saved_def_type;


// MSR access
static inline uint64_t vga_read_msr(uint32_t msr)
{
    uint32_t lo;
    uint32_t hi;

    __asm__ volatile (
        "rdmsr"
        : "=a"(lo), "=d"(hi)
        : "c"(msr)
    );

    return ((uint64_t)hi << 32) | lo;
}

// CPUID helpers
static bool vga_mtrr_supported(void)
{
    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;

    cpuid(0, &eax, &ebx, &ecx, &edx);

    if (eax < 1u)   return false;

    cpuid(1, &eax, &ebx, &ecx, &edx);

    // CPUID.01H:EDX[12] = MTRR support
    if ((edx & (1u << 12)) == 0)    return false;

    uint64_t cap = vga_read_msr(IA32_MTRRCAP);

    if ((cap & MTRRCAP_FIXED_SUPPORTED) == 0)  return false;
    if ((cap & MTRRCAP_WC_SUPPORTED) == 0)  return false;

    return true;
}

/* ------------------------------------------------------------
 * Apply a fixed-range MTRR configuration.
 *
 * Requires:
 *   - Paging disabled.
 *   - Single logical CPU.
 *   - MTRRs currently enabled.
 *   - Caller is executing privileged kernel code.
 *
 * The routine preserves the caller's interrupt-enable state.
 * ------------------------------------------------------------ */
static void vga_mtrr_apply(uint64_t fixed_a0000, uint64_t def_type)
{
    uint32_t old_cr0;
    uint32_t saved_flags = 0;

    uint32_t fixed_lo = (uint32_t)fixed_a0000;
    uint32_t fixed_hi = (uint32_t)(fixed_a0000 >> 32);

    uint32_t def_lo = (uint32_t)def_type;
    uint32_t def_hi = (uint32_t)(def_type >> 32);


    __asm__ volatile (
        "mov %%cr0, %0"
        : "=r"(old_cr0)
        :
        : "memory"
    );

    /*
     * The entire transition is kept in one assembly block.
     *
     * 1. Save EFLAGS and disable maskable interrupts.
     * 2. Enter no-fill cache mode (CD=1, NW=0).
     * 3. Flush caches.
     * 4. Disable MTRRs.
     * 5. Update the fixed-range register.
     * 6. Restore the desired MTRR default state.
     * 7. Flush caches again.
     * 8. Restore CR0 and EFLAGS.
     *
     * Paging is disabled, so a paging/TLB invalidation is
     * unnecessary in this specific kernel configuration.
     */

    __asm__ volatile (
        "pushfl\n\t"
        "popl %[flags]\n\t"

        "cli\n\t"

        // Enter no-fill cache mode.
        "mov %%cr0, %%eax\n\t"
        "and $0xDFFFFFFF, %%eax\n\t"  // Clear CR0.NW
        "or  $0x40000000, %%eax\n\t"  // Set CR0.CD
        "mov %%eax, %%cr0\n\t"

        "wbinvd\n\t"

        // Disable MTRRs by clearing IA32_MTRR_DEF_TYPE.E.
        "mov $0x2FF, %%ecx\n\t"
        "rdmsr\n\t"
        "and $0xFFFFF7FF, %%eax\n\t"
        "wrmsr\n\t"

        "wbinvd\n\t"

        // Write the fixed-range register.
        "mov $0x259, %%ecx\n\t"
        "movl %[fixed_lo], %%eax\n\t"
        "movl %[fixed_hi], %%edx\n\t"
        "wrmsr\n\t"

        // Restore the requested default MTRR state.
        "mov $0x2FF, %%ecx\n\t"
        "movl %[def_lo], %%eax\n\t"
        "movl %[def_hi], %%edx\n\t"
        "wrmsr\n\t"

        "wbinvd\n\t"

        // Restore original cache-control state.
        "movl %[old_cr0], %%eax\n\t"
        "mov %%eax, %%cr0\n\t"

        // Restore original interrupt-enable state.
        "pushl %[flags]\n\t"
        "popfl\n\t"

        : [flags] "+m"(saved_flags)
        : [fixed_lo] "m"(fixed_lo),
          [fixed_hi] "m"(fixed_hi),
          [def_lo]   "m"(def_lo),
          [def_hi]   "m"(def_hi),
          [old_cr0]  "m"(old_cr0)
        : "eax", "ecx", "edx", "cc", "memory"
    );
}

// Public API
bool vga_mtrr_init(void)
{
    if (g_vga_mtrr_enabled)     return true;
    if (!vga_mtrr_supported())  return false;

    uint64_t cap = vga_read_msr(IA32_MTRRCAP);
    uint64_t def_type = vga_read_msr(IA32_MTRR_DEF_TYPE);
    uint64_t fixed = vga_read_msr(IA32_MTRR_FIX16K_A0000);

    (void)cap;

    // This implementation expects the fixed-range MTRRs and global MTRR mechanism to be enabled already.
    if ((def_type & MTRR_DEF_ENABLE) == 0)      return false;
    if ((def_type & MTRR_FIXED_ENABLE) == 0)    return false;

    // Avoid claiming success if the target is already WC for an unknown reason; this module only tracks its own changes and saved configuration.
    g_saved_fixed_a0000 = fixed;
    g_saved_def_type = def_type;
    g_vga_mtrr_saved = true;

    // Replace only the four entries covering 0xA0000-0xAFFFF. Leave 0xB0000-0xBFFFF untouched.
    uint64_t desired = (fixed & 0xFFFFFFFF00000000ull) | VGA_WC_FIRST_64K;

    vga_mtrr_apply(desired, def_type);

    uint64_t verify = vga_read_msr(IA32_MTRR_FIX16K_A0000);

    if (verify != desired)
    {
        // Best-effort restoration if verification fails.
        vga_mtrr_apply(g_saved_fixed_a0000, g_saved_def_type);
        g_vga_mtrr_saved = false;
        return false;
    }

    g_vga_mtrr_enabled = true;
    return true;
}

bool vga_mtrr_is_enabled(void)
{
    return g_vga_mtrr_enabled;
}

bool vga_mtrr_restore(void)
{
    if (!g_vga_mtrr_saved)  return false;

    vga_mtrr_apply(g_saved_fixed_a0000, g_saved_def_type);

    uint64_t verify_fixed = vga_read_msr(IA32_MTRR_FIX16K_A0000);
    uint64_t verify_def = vga_read_msr(IA32_MTRR_DEF_TYPE);

    if (verify_fixed != g_saved_fixed_a0000 || verify_def != g_saved_def_type)
    {
        return false;
    }

    g_vga_mtrr_enabled = false;
    g_vga_mtrr_saved = false;

    return true;
}
