
// ACPI.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

/*

RSDP
 │
 ├── RSDT/XSDT
 │
 └── FADT
      │
      ├── PM1a_CNT_BLK
      ├── PM1b_CNT_BLK
      │
      └── DSDT
           │
           └── \_S5_
                │
                ├── SLP_TYPa
                └── SLP_TYPb

PM1a = SLP_TYP_A << 10 | SLP_EN
PM1b = SLP_TYP_B << 10 | SLP_EN

NOTE: not an AML interpreter. Doing a narrowly targeted parse of one known ACPI object, \_S5.
WARNING: Only scanning the DSDT byte stream looking for _S5_. _S5_ could theoretically appear as bytes inside another AML object or buffer -> might fail!
TODO: Older ACPI systems can expose an FADT where the OS may need to issue: outb(SMI_CMD, ACPI_ENABLE)...

*/

#include "ACPI.h"
#include "SIMD.h"
#include "cpu.h"
#include "framebuffer.h"
#include "pit.h"
#include "HD_audio.h"
#include "speaker.h"

#include "game_save.h"  // TODO ugly dependency

#include <stdint.h>
#include <stdbool.h>

#define ACPI_RSDP_SIGNATURE_0  'R'
#define ACPI_RSDP_SIGNATURE_1  'S'
#define ACPI_RSDP_SIGNATURE_2  'D'
#define ACPI_RSDP_SIGNATURE_3  ' '
#define ACPI_RSDP_SIGNATURE_4  'P'
#define ACPI_RSDP_SIGNATURE_5  'T'
#define ACPI_RSDP_SIGNATURE_6  'R'
#define ACPI_RSDP_SIGNATURE_7  ' '

#define ACPI_RSDT_SIGNATURE_0  'R'
#define ACPI_RSDT_SIGNATURE_1  'S'
#define ACPI_RSDT_SIGNATURE_2  'D'
#define ACPI_RSDT_SIGNATURE_3  'T'

#define ACPI_XSDT_SIGNATURE_0  'X'
#define ACPI_XSDT_SIGNATURE_1  'S'
#define ACPI_XSDT_SIGNATURE_2  'D'
#define ACPI_XSDT_SIGNATURE_3  'T'

#define ACPI_FADT_SIGNATURE_0  'F'
#define ACPI_FADT_SIGNATURE_1  'A'
#define ACPI_FADT_SIGNATURE_2  'C'
#define ACPI_FADT_SIGNATURE_3  'P'

#define ACPI_DSDT_SIGNATURE_0  'D'
#define ACPI_DSDT_SIGNATURE_1  'S'
#define ACPI_DSDT_SIGNATURE_2  'D'
#define ACPI_DSDT_SIGNATURE_3  'T'

#define ACPI_RSDP_MIN_LENGTH      20u
#define ACPI_RSDP_V2_LENGTH       36u

#define ACPI_EBDA_POINTER         0x040Eu

#define ACPI_BIOS_BEGIN           0x000E0000u
#define ACPI_BIOS_END             0x00100000u

#define ACPI_EBDA_MAX             0x000A0000u

#define ACPI_SEARCH_STEP          16u

#define ACPI_PM1_SLP_TYP_SHIFT    10u
#define ACPI_PM1_SLP_TYP_MASK     (7u << ACPI_PM1_SLP_TYP_SHIFT)
#define ACPI_PM1_SLP_EN           (1u << 13)

#define ACPI_FADT_FLAG_HW_REDUCED (1u << 20)

#define ACPI_FADT_PM1A_OFFSET     64u
#define ACPI_FADT_PM1B_OFFSET     68u
#define ACPI_FADT_DSDT_OFFSET     40u
#define ACPI_FADT_PM1_CNT_LEN     89u
#define ACPI_FADT_FLAGS_OFFSET    112u
#define ACPI_FADT_X_DSDT_OFFSET   140u

#define ACPI_SLP_S5 5u

#define ACPI_AML_NAME_OP       0x08u
#define ACPI_AML_PACKAGE_OP    0x12u
#define ACPI_AML_BYTE_PREFIX   0x0Au
#define ACPI_AML_WORD_PREFIX   0x0Bu
#define ACPI_AML_DWORD_PREFIX  0x0Cu
#define ACPI_AML_QWORD_PREFIX  0x0Eu

typedef struct
{
    uint8_t revision;
    uint32_t rsdt;
    uint32_t xsdt;
    uint32_t length;
    bool valid;
} ACPI_ROOT_INFO;

typedef struct
{
    uint32_t address;
    uint32_t length;
    uint8_t revision;

    uint32_t dsdt;

    uint32_t pm1a_control;
    uint32_t pm1b_control;

    uint8_t pm1_control_length;

    uint32_t flags;

    bool hw_reduced;
} ACPI_FADT_INFO;

typedef struct
{
    uint16_t pm1a;
    uint16_t pm1b;
    uint8_t slp_typ_a;
    uint8_t slp_typ_b;
    uint8_t initialized;
    uint8_t valid;
} ACPI_STATE;

static ACPI_STATE g_acpi;

//NOTE: UEFI Transition code must establish a usable 32-bit execution environment with identity-accessible physical memory because ACPI implementation directly dereferences physical addresse.
static uint8_t acpi_read8(uint32_t address)
{
    uint8_t value;

    __asm__ volatile (
        "movb (%1), %0"
        : "=q"(value)
        : "r"(address)
        : "memory"
    );

    return value;
}

static uint16_t acpi_read16(uint32_t address)
{
    uint16_t value;

    value  = (uint16_t)acpi_read8(address);
    value |= (uint16_t)acpi_read8(address + 1u) << 8;

    return value;
}

static uint32_t acpi_read32(uint32_t address)
{
    uint32_t value;

    value  = (uint32_t)acpi_read8(address);
    value |= (uint32_t)acpi_read8(address + 1u) << 8;
    value |= (uint32_t)acpi_read8(address + 2u) << 16;
    value |= (uint32_t)acpi_read8(address + 3u) << 24;

    return value;
}

static uint64_t acpi_read64(uint32_t address)
{
    uint64_t value;

    value  = (uint64_t)acpi_read8(address);
    value |= (uint64_t)acpi_read8(address + 1u) << 8;
    value |= (uint64_t)acpi_read8(address + 2u) << 16;
    value |= (uint64_t)acpi_read8(address + 3u) << 24;
    value |= (uint64_t)acpi_read8(address + 4u) << 32;
    value |= (uint64_t)acpi_read8(address + 5u) << 40;
    value |= (uint64_t)acpi_read8(address + 6u) << 48;
    value |= (uint64_t)acpi_read8(address + 7u) << 56;

    return value;
}

static bool acpi_signature(
    uint32_t address,
    char a,
    char b,
    char c,
    char d
)
{
    return
        acpi_read8(address + 0u) == (uint8_t)a &&
        acpi_read8(address + 1u) == (uint8_t)b &&
        acpi_read8(address + 2u) == (uint8_t)c &&
        acpi_read8(address + 3u) == (uint8_t)d;
}

static bool acpi_rsdp_signature(uint32_t address)
{
    return
        acpi_read8(address + 0u) == ACPI_RSDP_SIGNATURE_0 &&
        acpi_read8(address + 1u) == ACPI_RSDP_SIGNATURE_1 &&
        acpi_read8(address + 2u) == ACPI_RSDP_SIGNATURE_2 &&
        acpi_read8(address + 3u) == ACPI_RSDP_SIGNATURE_3 &&
        acpi_read8(address + 4u) == ACPI_RSDP_SIGNATURE_4 &&
        acpi_read8(address + 5u) == ACPI_RSDP_SIGNATURE_5 &&
        acpi_read8(address + 6u) == ACPI_RSDP_SIGNATURE_6 &&
        acpi_read8(address + 7u) == ACPI_RSDP_SIGNATURE_7;
}

static bool acpi_checksum(uint32_t address, uint32_t length)
{
    uint32_t i;
    uint8_t sum;

    sum = 0;

    for (i = 0; i < length; ++i)    sum = (uint8_t)(sum + acpi_read8(address + i));

    return sum == 0;
}

static bool acpi_range_valid(uint32_t address, uint32_t length)
{
    if (length == 0)    return false;
    if (address > 0xFFFFFFFFu - (length - 1u))  return false;

    return true;
}

static bool acpi_sdt_valid(uint32_t address)
{
    uint32_t length;

    if (!acpi_range_valid(address, 36u)) return false;

    length = acpi_read32(address + 4u);

    if (length < 36u) return false;

    if (!acpi_range_valid(address, length)) return false;

    return acpi_checksum(address, length);
}

static uint32_t acpi_find_rsdp_range(uint32_t begin, uint32_t end)
{
    uint32_t address;

    if (end <= begin)  return 0;

    if (end - begin < 20u)  return 0;

    for (address = begin; address <= end - 20u; address += ACPI_SEARCH_STEP)
    {
        if (!acpi_rsdp_signature(address))  continue;

        if (!acpi_checksum(address, 20u))  continue;

        if (acpi_read8(address + 15u) < 2u)  return address;

        {
            uint32_t length;

            length = acpi_read32(address + 20u);

            if (length < ACPI_RSDP_V2_LENGTH)    continue;

            if (!acpi_range_valid(address, length))    continue;

            if (!acpi_checksum(address, length))    continue;

            return address;
        }
    }

    return 0;
}

static uint32_t acpi_find_rsdp(void)
{
    uint16_t ebda_segment;
    uint32_t ebda;
    uint32_t rsdp;

    ebda_segment = acpi_read16(ACPI_EBDA_POINTER);
    ebda = (uint32_t)ebda_segment << 4;

    if (ebda != 0 && ebda < ACPI_EBDA_MAX)
    {
        rsdp = acpi_find_rsdp_range(ebda, ebda + 1024u);

        if (rsdp != 0)  return rsdp;
    }

    rsdp = acpi_find_rsdp_range(ACPI_BIOS_BEGIN, ACPI_BIOS_END);

    return rsdp;
}

static bool acpi_get_root(uint32_t rsdp, ACPI_ROOT_INFO *root)
{

    root->revision = acpi_read8(rsdp + 15u);
    root->rsdt = acpi_read32(rsdp + 16u);
    root->xsdt = 0;
    root->length = 20u;
    root->valid = false;

    if (root->revision >= 2u)
    {
        uint32_t length;
        uint64_t xsdt64;

        length = acpi_read32(rsdp + 20u);

        if (length < ACPI_RSDP_V2_LENGTH)       return false;
        if (!acpi_range_valid(rsdp, length))    return false;
        if (!acpi_checksum(rsdp, length))       return false;

        xsdt64 = acpi_read64(rsdp + 24u);

        if (xsdt64 <= 0xFFFFFFFFull)    root->xsdt = (uint32_t)xsdt64;

        root->length = length;  // unused..?
    }
    else
    {
        if (!acpi_checksum(rsdp, 20u))  return false;
    }

    if (root->xsdt != 0)
    {
        if (acpi_signature(root->xsdt, 'X', 'S', 'D', 'T') && acpi_sdt_valid(root->xsdt))
        {
            root->valid = true;
            return true;
        }
    }

    if (root->rsdt != 0)
    {
        if (acpi_signature(root->rsdt, 'R', 'S', 'D', 'T') && acpi_sdt_valid(root->rsdt))
        {
            root->valid = true;
            return true;
        }
    }

    return false;
}

static uint32_t acpi_find_fadt_rsdt(uint32_t rsdt)
{
    uint32_t length;
    uint32_t entries;
    uint32_t i;

    length = acpi_read32(rsdt + 4u);

    if (length < 36u)   return 0;

    entries = (length - 36u) / 4u;

    for (i = 0; i < entries; ++i)
    {
        uint32_t table;

        table = acpi_read32(rsdt + 36u + i * 4u);

        if (table == 0) continue;

        if (!acpi_sdt_valid(table))  continue;

        if (acpi_signature(table, 'F', 'A', 'C', 'P'))  return table;
    }

    return 0;
}

static uint32_t acpi_find_fadt_xsdt(uint32_t xsdt)
{
    uint32_t length;
    uint32_t entries;
    uint32_t i;

    length = acpi_read32(xsdt + 4u);

    if (length < 36u)   return 0;

    entries = (length - 36u) / 8u;

    for (i = 0; i < entries; ++i)
    {
        uint64_t table64;
        uint32_t table;

        table64 = acpi_read64(xsdt + 36u + i * 8u);

        if (table64 == 0 || table64 > 0xFFFFFFFFull)  continue;

        table = (uint32_t)table64;

        if (!acpi_sdt_valid(table))  continue;

        if (acpi_signature(table, 'F', 'A', 'C', 'P'))  return table;
    }

    return 0;
}

static uint32_t acpi_find_fadt(const ACPI_ROOT_INFO *root)
{
    uint32_t fadt;

    if (root->xsdt != 0)
    {
        fadt = acpi_find_fadt_xsdt(root->xsdt);

        if (fadt != 0)  return fadt;
    }

    if (root->rsdt != 0)
    {
        fadt = acpi_find_fadt_rsdt(root->rsdt);

        if (fadt != 0)  return fadt;
    }

    return 0;
}

static bool acpi_get_fadt(uint32_t address, ACPI_FADT_INFO *fadt)
{
    uint32_t length;
    uint32_t dsdt;
    uint64_t x_dsdt;

    if (!acpi_sdt_valid(address))  return false;

    length = acpi_read32(address + 4u);

    if (length < 116u)  return false;

    fadt->address = address;
    fadt->length = length;
    fadt->revision = acpi_read8(address + 8u);

    dsdt = acpi_read32(address + ACPI_FADT_DSDT_OFFSET);

    x_dsdt = 0;

    if (length >= ACPI_FADT_X_DSDT_OFFSET + 8u) x_dsdt = acpi_read64(address + ACPI_FADT_X_DSDT_OFFSET);

    if (x_dsdt != 0 && x_dsdt <= 0xFFFFFFFFull) fadt->dsdt = (uint32_t)x_dsdt;
    else
        fadt->dsdt = dsdt;

    fadt->pm1a_control       = acpi_read32(address + ACPI_FADT_PM1A_OFFSET);
    fadt->pm1b_control       = acpi_read32(address + ACPI_FADT_PM1B_OFFSET);
    fadt->pm1_control_length = acpi_read8(address + ACPI_FADT_PM1_CNT_LEN);
    fadt->flags              = acpi_read32(address + ACPI_FADT_FLAGS_OFFSET);
    fadt->hw_reduced         = (fadt->flags & ACPI_FADT_FLAG_HW_REDUCED) != 0;

    if (fadt->dsdt == 0)                                    return false;
    if (!acpi_sdt_valid(fadt->dsdt))                        return false;
    if (!acpi_signature(fadt->dsdt, 'D', 'S', 'D', 'T'))    return false;

    return true;
}

static bool acpi_aml_pkg_length(
    uint32_t address,
    uint32_t limit,
    uint32_t *length,
    uint32_t *encoded
)
{
    uint8_t lead;
    uint32_t follow;
    uint32_t byte_count;
    uint32_t value;
    uint32_t i;

    if (address >= limit)   return false;

    lead = acpi_read8(address);

    follow = (uint32_t)(lead >> 6);

    if (follow > 3u)   return false;

    byte_count = follow + 1u;

    if (address + byte_count > limit)   return false;

    if (follow == 0u)
    {
        value = lead & 0x3Fu;
    }
    else
    {
        value = lead & 0x0Fu;

        for (i = 0; i < follow; ++i)
        {
            value |= (uint32_t)acpi_read8(address + 1u + i) << (4u + i * 8u);
        }
    }

    *length = value;
    *encoded = byte_count;

    return true;
}

static bool acpi_aml_integer(
    uint32_t address,
    uint32_t limit,
    uint64_t *value,
    uint32_t *used
)
{
    uint8_t opcode;

    if (address >= limit)   return false;

    opcode = acpi_read8(address);

    if (opcode == 0x00u)
    {
        *value = 0;
        *used = 1u;
        return true;
    }

    if (opcode == 0x01u)
    {
        *value = 1;
        *used = 1u;
        return true;
    }

    if (opcode == 0x0Au)
    {
        if (address + 2u > limit)   return false;

        *value = acpi_read8(address + 1u);
        *used = 2u;
        return true;
    }

    if (opcode == ACPI_AML_WORD_PREFIX)
    {
        if (address + 3u > limit)   return false;

        *value = acpi_read16(address + 1u);
        *used = 3u;
        return true;
    }

    if (opcode == ACPI_AML_DWORD_PREFIX)
    {
        if (address + 5u > limit)   return false;

        *value = acpi_read32(address + 1u);
        *used = 5u;
        return true;
    }

    if (opcode == ACPI_AML_QWORD_PREFIX)
    {
        if (address + 9u > limit)   return false;

        *value = acpi_read64(address + 1u);
        *used = 9u;
        return true;
    }

    return false;
}

// TODO scanning every byte of the DSDT AML, rather than actually walking AML objects; _S5 is normally represented with:
/*
NameOp
NameSeg "_S5_"
PackageOp
PkgLength
NumElements
Integer
Integer
*/

static bool acpi_find_s5(
    uint32_t dsdt,
    uint8_t *slp_typ_a,
    uint8_t *slp_typ_b
)
{
    uint32_t length;
    uint32_t aml_begin;
    uint32_t aml_end;
    uint32_t p;

    length = acpi_read32(dsdt + 4u);

    if (length < 36u)   return false;

    aml_begin = dsdt + 36u;
    aml_end = dsdt + length;

    for (p = aml_begin; p + 8u < aml_end; ++p)
    {
        uint32_t package_length;
        uint32_t package_encoded;
        uint32_t package_begin;
        uint32_t package_end;
        uint8_t elements;
        uint64_t value_a;
        uint64_t value_b;
        uint32_t used;

        if (acpi_read8(p + 0u) != ACPI_AML_NAME_OP)     continue;
        if (acpi_read8(p + 1u) != '_')                  continue;
        if (acpi_read8(p + 2u) != 'S')                  continue;
        if (acpi_read8(p + 3u) != '5')                  continue;
        if (acpi_read8(p + 4u) != '_')                  continue;
        if (acpi_read8(p + 5u) != ACPI_AML_PACKAGE_OP)  continue;

        if (!acpi_aml_pkg_length(
            p + 6u,
            aml_end,
            &package_length,
            &package_encoded))
            continue;

        if (package_length < package_encoded + 1u)  continue;

        package_begin = p + 6u + package_encoded;
        package_end = p + 6u + package_length;

        if (package_end > aml_end)          continue;
        if (package_begin >= package_end)   continue;

        elements = acpi_read8(package_begin);

        if (elements < 2u)   continue;

        package_begin++;

        if (!acpi_aml_integer(
            package_begin,
            package_end,
            &value_a,
            &used))
            continue;

        package_begin += used;

        if (!acpi_aml_integer(
            package_begin,
            package_end,
            &value_b,
            &used))
            continue;

        if (value_a > 7u || value_b > 7u)   continue;

        *slp_typ_a = (uint8_t)value_a;
        *slp_typ_b = (uint8_t)value_b;

        return true;
    }

    return false;
}


static bool acpi_initialize_at(uint32_t rsdp)
{
    uint32_t fadt_address;
    ACPI_ROOT_INFO root;
    ACPI_FADT_INFO fadt;
    uint8_t slp_a;
    uint8_t slp_b;

    g_acpi.pm1a = 0;
    g_acpi.pm1b = 0;
    g_acpi.slp_typ_a = 0;
    g_acpi.slp_typ_b = 0;
    g_acpi.initialized = 0;
    g_acpi.valid = 0;

    if (rsdp == 0) return false;

    if (!acpi_rsdp_signature(rsdp)) return false;

    if (!acpi_checksum(rsdp, 20u)) return false;

    if (!acpi_get_root(rsdp, &root)) return false;

    fadt_address = acpi_find_fadt(&root);

    if (fadt_address == 0) return false;
    if (!acpi_get_fadt(fadt_address, &fadt)) return false;
    if (fadt.hw_reduced) return false;
    if (fadt.pm1_control_length < 2u) return false;
    if (fadt.pm1a_control == 0) return false;
    if (fadt.pm1a_control > 0xFFFFu) return false;
    if (fadt.pm1b_control > 0xFFFFu) return false;

    if (!acpi_find_s5(fadt.dsdt, &slp_a, &slp_b)) return false;

    g_acpi.pm1a = (uint16_t)fadt.pm1a_control;
    g_acpi.pm1b = (uint16_t)fadt.pm1b_control;

    g_acpi.slp_typ_a = slp_a;
    g_acpi.slp_typ_b = slp_b;

    g_acpi.initialized = 1;
    g_acpi.valid = 1;

    return true;
}

bool acpi_init_from_rsdp(uint64_t rsdp_address)
{
    if (rsdp_address == 0 || rsdp_address > UINT32_MAX)
        return false;

    return acpi_initialize_at((uint32_t)rsdp_address);
}

bool acpi_init(void)
{
    uint32_t rsdp = acpi_find_rsdp();

    if (rsdp == 0)
        return false;

    return acpi_initialize_at(rsdp);
}

static uint16_t acpi_pm1_sleep_value(uint16_t current, uint8_t slp_typ)
{
    current &= (uint16_t)~ACPI_PM1_SLP_TYP_MASK;
    current |= (uint16_t)((uint16_t)slp_typ << ACPI_PM1_SLP_TYP_SHIFT);
    current |= ACPI_PM1_SLP_EN;

    return current;
}

bool acpi_poweroff(void)
{
    uint16_t value;

    if (!g_acpi.initialized)  return false;
    if (!g_acpi.valid)  return false;

    value = cpu_in16(g_acpi.pm1a);
    value = acpi_pm1_sleep_value(value, g_acpi.slp_typ_a);

    cpu_out16(g_acpi.pm1a, value);

    if (g_acpi.pm1b != 0)
    {
        value = cpu_in16(g_acpi.pm1b);
        value = acpi_pm1_sleep_value(value, g_acpi.slp_typ_b);

        cpu_out16(g_acpi.pm1b, value);
    }

    return true;
}

static void show_system_screen(uint8_t red, uint8_t green, uint8_t blue)
{
    volatile uint8_t *fb = (volatile uint8_t *)FB_BASE;

    simd_vga_modex_enable_all_planes();

    cpu_out8(0x3C8, 1);
    cpu_out8(0x3C9, red);
    cpu_out8(0x3C9, green);
    cpu_out8(0x3C9, blue);

    for (uint32_t i = 0; i < FB_PAGE_BYTES; ++i)    fb[i] = 1;
    for (uint32_t i = 0; i < FB_PAGE_BYTES; ++i)    fb[FB_PAGE_BYTES + i] = 1;
}

void shutdown(void)
{
    game_save_before_power_transition();                 // 💾

    if (hda_pcm_is_running())
        hda_pcm_stop();

    hda_shutdown();

    speaker_disable();

    show_system_screen(0, 0, 50);   // 🔵

    pit_sleep_ticks((g_fps_target_rate / 2u) ? (g_fps_target_rate / 2u) : 1u);  // 💤

    cpu_cli();

    if (acpi_poweroff()) // 💀
    {
        for (;;)
            cpu_hlt();
    }

    for (;;)
        cpu_hlt();
}

void reboot(void)
{
    game_save_before_power_transition();                 // 💾

    if (hda_pcm_is_running())
        hda_pcm_stop();

    hda_shutdown(); // 🎶➡️🪦

    speaker_disable();  // 🪓 Kill the Earbleeder!

    show_system_screen(0, 20, 0);   // 🟢

    pit_sleep_ticks((g_fps_target_rate / 2u) ? (g_fps_target_rate / 2u) : 1u);  // 💤

    cpu_cli();

    // 🧛 Drain stale 8042 output...
    for (uint32_t i = 0; i < 100000; ++i)
    {
        uint8_t status = cpu_in8(0x64);

        if (!(status & 0x01))
            break;

        (void)cpu_in8(0x60);
    }

    // 🪫 Wait for the controller input buffer to become empty...
    for (uint32_t i = 0; i < 1000000; ++i)
    {
        if (!(cpu_in8(0x64) & 0x02))
        {
            cpu_out8(0x64, 0xFE);
            break;  // 🪦 If reset works, execution never gets here.
        }
    }

    shutdown();  // 🎇 something went wrong...

    for (;;)
        cpu_hlt();  // 🪢 Reset failed or controller isn't responding. Hang up!
}
