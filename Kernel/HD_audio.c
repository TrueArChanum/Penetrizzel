
// HD_audio.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

// BUG?  register-access bug: writing 32 bits to a 24-bit register? nah...

/* TODO
 * ============================================================================
 * HDA AUDIO DRIVER — CURRENT CAPABILITIES AND FUTURE ROADMAP
 * ============================================================================
 *
 * PURPOSE
 * -------
 * This driver implements a first working playback path for Intel High
 * Definition Audio (HDA) compatible controllers. The goal is to provide
 * kernel-level audio playback on a growing range of physical computers and
 * virtual machines without requiring a separate driver for every soundcard.
 *
 *
 * CURRENTLY IMPLEMENTED
 * ---------------------
 *
 * 1. PCI CONTROLLER DISCOVERY
 *    - Searches PCI devices using the HDA class/subclass rather than relying
 *      exclusively on a list of controller vendor/device IDs.
 *    - Maps the controller's MMIO register region through the supplied
 *      mapping callbacks, or uses the supported identity-mapping fallback.
 *    - Reads controller capabilities, including version, stream counts,
 *      serial data output information, and the 64-bit DMA capability flag.
 *    - Resets the controller and initializes the command/response machinery.
 *    - Can try another HDA controller when a candidate fails initialization
 *      or PCM setup.
 *    - CURRENT LIMITATION: only one controller is active at a time because
 *      controller state is stored in the global g_hda instance.
 *
 * 2. CODEC COMMUNICATION AND DISCOVERY
 *    - Uses the CORB (Command Output Ring Buffer) to send codec verbs.
 *    - Uses the RIRB (Response Input Ring Buffer) to receive codec responses.
 *    - Selects supported ring sizes based on controller-reported capabilities.
 *    - Reads codec identity and revision information.
 *    - Enumerates function groups, widgets, connections, and pin information.
 *    - CURRENT LIMITATION: codec selection still contains a vendor allowlist.
 *      A codec outside that list can be rejected before its topology is
 *      examined, even if it could support playback.
 *
 * 3. PLAYBACK-PATH DISCOVERY AND CONFIGURATION
 *    - Examines codec topology to find a usable output path.
 *    - Uses pin and widget information to identify a playback candidate.
 *    - Configures the selected path's connections and relevant amplifier,
 *      pin-control, and EAPD settings where applicable.
 *    - CURRENT LIMITATION: topology discovery does not guarantee that every
 *      codec's routing, amplifier behavior, jack arrangement, or board-specific
 *      configuration will work correctly.
 *
 * 4. PCM PLAYBACK
 *    - Sets up an output stream using a buffer descriptor list (BDL) and DMA.
 *    - Configures the current playback path for 48,000 Hz, stereo, 16-bit PCM.
 *    - Starts and stops the output stream and tracks playback position.
 *    - Services the PCM buffer through a fill callback.
 *    - Supports audio-client ownership so one client can own the playback
 *      stream at a time and ownership can be switched.
 *    - Handles the PCM buffer's wraparound during continuous playback.
 *    - CURRENT LIMITATION: this is a fixed-format playback implementation,
 *      not a general audio mixer or a complete audio subsystem.
 *
 * 5. DMA AND FAILURE CHECKS
 *    - Allocates and validates CORB, RIRB, BDL, and PCM DMA buffers.
 *    - Checks MMIO access ranges and uses timeouts for several hardware waits.
 *    - Reports a number of initialization, command, and stream failures.
 *    - CURRENT LIMITATION: CORB/RIRB DMA addresses are currently restricted
 *      to the 32-bit address range. Full 64-bit DMA support is not implemented
 *      merely because the controller advertises 64-bit capability.
 *
 * TESTING STATUS
 * --------------
 * The current implementation has reportedly produced working playback on
 * two physical computers and in QEMU. This is a useful baseline, but it does
 * not prove compatibility with every HDA controller, codec, motherboard, or
 * audio output.
 *
 *
 * FUTURE ROADMAP — IMPLEMENT IN STAGES
 * ------------------------------------
 *
 * PHASE 1: MAKE HARDWARE SUPPORT VISIBLE
 *    - Log controller PCI vendor/device IDs and HDA version.
 *    - Log codec address, vendor/device ID, revision, and subsystem ID.
 *    - Log discovered function groups, output pins, widgets, and selected path.
 *    - Log the selected PCM format, DMA addresses, stream state, and errors.
 *    - Distinguish "controller detected", "codec detected", "path configured",
 *      "stream started", and "audio audibly verified".
 *    - Keep diagnostics useful enough that another person can submit a report
 *      without needing to understand the driver's internal implementation.
 *
 * PHASE 2: REMOVE THE CODEC VENDOR BOTTLENECK (!)
 *    - Replace the codec vendor allowlist with capability/topology-based
 *      discovery.
 *    - Accept a codec only when its function groups and discovered topology
 *      expose a playback path the driver knows how to configure.
 *    - Reject malformed, incomplete, unsupported, or out-of-range topology
 *      safely, with a diagnostic explaining why.
 *    - Do not assume that removing the allowlist alone makes every codec work.
 *
 * PHASE 3: IMPROVE PLAYBACK-PATH SELECTION
 *    - Handle codecs with multiple output pins, converters, and possible paths.
 *    - Improve route selection using pin defaults, connection lists, widget
 *      capabilities, and amplifier capabilities.
 *    - Validate topology limits before storing reported widgets, connections,
 *      pins, and other variable-length data in fixed-size arrays.
 *    - Improve handling of codecs that require different pin, amplifier,
 *      EAPD, or connection configuration.
 *
 * PHASE 4: MAKE PCM FORMAT SELECTION CAPABILITY-DRIVEN
 *    - Read and interpret the selected converter's supported PCM formats.
 *    - Select a format supported by both the codec path and the controller.
 *    - Add sample-rate, channel-count, and sample-width alternatives only
 *      when the PCM pipeline can generate and describe them correctly.
 *    - Keep 48 kHz, stereo, 16-bit playback as a known-good fallback.
 *
 * PHASE 5: STRENGTHEN DMA AND HARDWARE RECOVERY
 *    - Audit DMA alignment, allocation bounds, physical addresses, and BDL
 *      entries against the HDA requirements.
 *    - Add proper 64-bit DMA support if the kernel DMA allocator and address
 *      handling can safely provide it; otherwise retain the 32-bit restriction.
 *    - Improve stream error reporting and recovery from controller/codec
 *      timeouts, buffer errors, and failed stream starts.
 *    - Audit reset, teardown, and controller fallback paths for resource leaks
 *      and stale hardware state.
 *
 * PHASE 6: BUILD TESTS THAT DO NOT REQUIRE PHYSICAL HARDWARE
 *    - Unit-test pure logic such as format selection, connection traversal,
 *      bounds checks, BDL construction, and PCM position/wraparound handling.
 *    - Add a fake-register or mocked hardware backend for controller state
 *      transitions, timeouts, and error-path testing where practical.
 *    - Continue using QEMU as a repeatable regression environment.
 *    - Treat emulation as useful evidence, not proof that a physical codec,
 *      amplifier, jack, or motherboard routing works.
 *
 * PHASE 7: EXPAND REAL-HARDWARE COVERAGE
 *    - Publish a simple HDA compatibility report format.
 *    - Ask volunteer testers to run the driver on machines with different
 *      controller and codec IDs.
 *    - Record exact hardware IDs, driver results, and whether sound was
 *      actually heard.
 *    - Fix failures based on collected evidence instead of adding speculative
 *      device-specific workarounds.
 *
 * PHASE 8: OPTIONAL FEATURES — SEPARATE MILESTONES
 *    - Input/capture streams and microphone support.
 *    - Multiple simultaneous audio clients and software mixing.
 *    - Jack-change notifications and output switching.
 *    - HDMI/DisplayPort digital audio.
 *    - Multiple active HDA controllers.
 *    - Additional PCM formats and higher-level audio APIs.
 *
 * These features should not be considered implemented until their code paths
 * and tests exist.
 *
 *
 * COMPATIBILITY PRINCIPLE
 * -----------------------
 * Prefer capability-based discovery, conservative configuration, diagnostics,
 * and graceful failure over large lists of assumed-compatible device IDs.
 *
 * A successful initialization is not the same as verified audible playback.
 * Keep these outcomes separate in diagnostics and compatibility reports.
 *
 * ============================================================================
 */

#include "HD_audio.h"

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "../pit.h"
#include "../PCI.h"
#include "../kprintf.h"

#define HDA_BAR_INDEX                  0u

#define HDA_REG_GCAP                   0x00u
#define HDA_REG_VMIN                   0x02u
#define HDA_REG_VMAJ                   0x03u
#define HDA_REG_OUTPAY                 0x04u
#define HDA_REG_INPAY                  0x06u
#define HDA_REG_GCTL                   0x08u
#define HDA_REG_WAKEEN                 0x0Cu
#define HDA_REG_STATESTS               0x0Eu
#define HDA_REG_GSTS                   0x10u
#define HDA_REG_INTCTL                 0x20u
#define HDA_REG_INTSTS                 0x24u
#define HDA_REG_WALCLK                 0x30u

#define HDA_REG_CORBLBASE              0x40u
#define HDA_REG_CORBUBASE              0x44u
#define HDA_REG_CORBWP                 0x48u
#define HDA_REG_CORBRP                 0x4Au
#define HDA_REG_CORBCTL                0x4Cu
#define HDA_REG_CORBSTS                0x4Du
#define HDA_REG_CORBSIZE               0x4Eu

#define HDA_REG_RIRBLBASE              0x50u
#define HDA_REG_RIRBUBASE              0x54u
#define HDA_REG_RIRBWP                 0x58u
#define HDA_REG_RINTCNT                0x5Au
#define HDA_REG_RIRBCTL                0x5Cu
#define HDA_REG_RIRBSTS                0x5Du
#define HDA_REG_RIRBSIZE               0x5Eu

#define HDA_GCTL_CRST                  (1u << 0)

#define HDA_GCAP_64OK                  (1u << 0)

#define HDA_GCAP_NSDO_SHIFT            1u
#define HDA_GCAP_NSDO_MASK             0x3u

#define HDA_GCAP_BSS_SHIFT             3u
#define HDA_GCAP_BSS_MASK              0x1Fu

#define HDA_GCAP_ISS_SHIFT             8u
#define HDA_GCAP_ISS_MASK              0xFu

#define HDA_GCAP_OSS_SHIFT             12u
#define HDA_GCAP_OSS_MASK              0xFu

#define HDA_GSTS_FSTS                  (1u << 1)

#define HDA_CORBRP_RST                 0x8000u
#define HDA_RIRBWP_RST                0x8000u

#define HDA_DMA_PHYSICAL_LIMIT        0x100000000ull
#define HDA_DMA_PHYSICAL_MAX          0xFFFFFFFFull

#define HDA_CORBCTL_RUN                0x02u
#define HDA_CORBSTS_CMEI               0x01u


#define HDA_RIRBCTL_RUN                0x02u
#define HDA_RIRBCTL_RINTCTL            0x01u

#define HDA_RIRBSTS_RINTFL             0x01u
#define HDA_RIRBSTS_RIRBOIS            0x04u
#define HDA_RIRBSTS_MASK               0x05u


#define HDA_RING_SIZE_2                2u
#define HDA_RING_SIZE_16               16u
#define HDA_RING_SIZE_256              256u

#define HDA_RING_ENCODING_2            0x00u
#define HDA_RING_ENCODING_16           0x10u
#define HDA_RING_ENCODING_256          0x20u

#define HDA_CORB_SIZE_MASK             0x70u
#define HDA_RIRB_SIZE_MASK             0x70u

#define HDA_MIN_MMIO_SIZE              0x60u

#define HDA_TIMEOUT_MS                 100u

#define HDA_CORB_ENTRY_SIZE            4u
#define HDA_RIRB_ENTRY_SIZE            8u

#define HDA_CORB_ALIGNMENT             128u
#define HDA_RIRB_ALIGNMENT             128u

#define HDA_RIRB_RESPONSE_CODEC_MASK     0x0Fu
#define HDA_RIRB_RESPONSE_UNSOLICITED    (1u << 4)

#define HDA_RIRB_RESPONSE_EX_CODEC_MASK  0x0000000Fu
#define HDA_RIRB_RESPONSE_EX_UNSOLICITED (1u << 4)

#define HDA_CORB_POINTER_MASK            0x00FFu
#define HDA_RIRB_POINTER_MASK            0x00FFu


#define HDA_REG_STREAM_BASE             0x80u
#define HDA_REG_STREAM_DESCRIPTOR_SIZE 0x20u

#define HDA_STREAM_CTL1                 0x00u
#define HDA_STREAM_CTL2                 0x02u
#define HDA_STREAM_STATUS               0x03u
#define HDA_STREAM_LPIB                 0x04u
#define HDA_STREAM_CBL                  0x08u
#define HDA_STREAM_LVI                  0x0Cu
#define HDA_STREAM_FIFOW                0x0Eu
#define HDA_STREAM_FIFOS                0x10u
#define HDA_STREAM_FORMAT               0x12u
#define HDA_STREAM_BDPL                 0x18u
#define HDA_STREAM_BDPU                 0x1Cu

#define HDA_STREAM_CTL_RUN              (1u << 1)
#define HDA_STREAM_CTL_IOCE             (1u << 2)
#define HDA_STREAM_CTL_FEIE             (1u << 3)
#define HDA_STREAM_CTL_DEIE             (1u << 4)

#define HDA_STREAM_CTL_STREAM_TAG_SHIFT 20u
#define HDA_STREAM_CTL_STREAM_TAG_MASK  0x00F00000u

#define HDA_STREAM_STATUS_FIFO_ERROR    (1u << 0)   // TODO unused?
#define HDA_STREAM_STATUS_BUFFER_ERROR  (1u << 2)
#define HDA_STREAM_STATUS_DESC_ERROR    (1u << 4)

#define HDA_STREAM_LVI_MAX              255u

#define HDA_BDL_FLAG_IOC                (1u << 0)

#define HDA_STREAM_TAG_MIN              1u
#define HDA_STREAM_TAG_MAX              15u


//BEGIN Hardcoded stuff
// HACK quick&dirty TEST before refactoring the hardcoded stuff
#define HDA_TARGET_CONTROLLER_VENDOR_AMD       0x1022u
#define HDA_TARGET_CONTROLLER_DEVICE_AMD       0x1487u

#define HDA_TARGET_CONTROLLER_VENDOR_INTEL     0x8086u

#define HDA_TARGET_CONTROLLER_DEVICE_ICH9      0x293Eu
#define HDA_TARGET_CONTROLLER_DEVICE_ICH9_ALT  0x293Fu

#define HDA_TARGET_CONTROLLER_DEVICE_SUNRISE   0x9D71u

#define HDA_TARGET_CODEC_VENDOR_REALTEK       0x10ECu

#define HDA_TARGET_CODEC_DEVICE_ALC1220       0x1220u
#define HDA_TARGET_CODEC_DEVICE_ALC282        0x0282u

#define HDA_TARGET_CODEC_ID_REALTEK_ALC1220   0x10EC1220u
#define HDA_TARGET_CODEC_ID_REALTEK_ALC282    0x10EC0282u

#define HDA_TARGET_CODEC_VENDOR_QEMU           0x1AF4u
#define HDA_TARGET_CODEC_DEVICE_QEMU_DUPLEX    0x0020u
#define HDA_TARGET_CODEC_DEVICE_QEMU_HDA       0x0022u

#define HDA_TARGET_CODEC_ID_QEMU_DUPLEX        0x1AF40020u

#define HDA_TARGET_CODEC_ID_QEMU_HDA           0x1AF40022u


// Ownership stuff
static HDA_AUDIO_OWNER g_hda_audio_owner = HDA_AUDIO_OWNER_NONE;


typedef struct
{
    DMA_BUFFER buffer;

    uint16_t entry_count;
    uint16_t entry_mask;

    uint16_t write_pointer;
} HDA_CORB;


typedef struct
{
    DMA_BUFFER buffer;

    uint16_t entry_count;
    uint16_t entry_mask;

    uint16_t response_pointer;
} HDA_RIRB;


typedef struct
{
    uint32_t response;
    uint32_t response_ex;
} HDA_CODEC_RESPONSE;


typedef struct
{
    bool initialized;
    bool available;

    const PCI_DEVICE *pci;

    volatile uint8_t *mmio;
    uint32_t mmio_size;

    PCI_MMIO_UNMAP unmap;
    bool using_identity_map;    // TODO

    uint16_t gcap;

    uint8_t version_major;
    uint8_t version_minor;

    uint16_t output_streams;
    uint16_t input_streams;
    uint16_t bidirectional_streams;

    uint8_t number_of_serial_data_outputs;

    bool supports_64bit;

    uint16_t codec_state;

    HDA_CORB corb;
    HDA_RIRB rirb;

    uint16_t codec_mask;

    HDA_CODEC_TOPOLOGY topology;

    HDA_PCM_STREAM pcm; // Pulse Code Modulation

} HDA_CONTROLLER;


static HDA_CONTROLLER g_hda;

static bool g_enabled = true;


static void hda_zero(
    void *address,
    uint32_t size)
{
    uint8_t *bytes;

    if (address == 0)
        return;

    bytes = (uint8_t *)address;

    for (uint32_t i = 0; i < size; ++i)
        bytes[i] = 0;
}

static bool hda_range_valid(
    uint32_t offset,
    uint32_t size)
{
    if (!g_hda.initialized ||
        g_hda.mmio == 0)
    {
        return false;
    }

    if (offset > g_hda.mmio_size)
        return false;

    if (size > g_hda.mmio_size - offset)
        return false;

    return true;
}

static uint8_t hda_read8(
    uint32_t offset)
{
    if (!hda_range_valid(
            offset,
            sizeof(uint8_t)))
    {
        return 0;
    }

    return g_hda.mmio[offset];
}

static uint16_t hda_read16(
    uint32_t offset)
{
    volatile uint16_t *p;

    if (!hda_range_valid(
        offset,
        sizeof(uint16_t)))
    {
        return 0;
    }

    p =
    (volatile uint16_t *)&g_hda.mmio[offset];

    return *p;
}

static uint32_t hda_read32(
    uint32_t offset)
{
    volatile uint32_t *p;

    if (!hda_range_valid(
        offset,
        sizeof(uint32_t)))
    {
        return 0;
    }

    p =
    (volatile uint32_t *)&g_hda.mmio[offset];

    return *p;
}

static void hda_write8(
    uint32_t offset,
    uint8_t value)
{
    if (!hda_range_valid(
        offset,
        sizeof(uint8_t)))
    {
        return;
    }

    g_hda.mmio[offset] = value;
}

static void hda_write16(
    uint32_t offset,
    uint16_t value)
{
    volatile uint16_t *p;

    if (!hda_range_valid(
        offset,
        sizeof(uint16_t)))
    {
        return;
    }

    p =
    (volatile uint16_t *)&g_hda.mmio[offset];

    *p =
    value;
}

static void hda_write32(
    uint32_t offset,
    uint32_t value)
{
    volatile uint32_t *p;

    if (!hda_range_valid(
        offset,
        sizeof(uint32_t)))
    {
        return;
    }

    p =
    (volatile uint32_t *)&g_hda.mmio[offset];

    *p =
    value;
}
// ###

static void *hda_identity_map(
    uint64_t physical_address,
    uint32_t size)
{
    if (physical_address > 0xFFFFFFFFull)
        return 0;

    if (size == 0)
        return 0;

    if (physical_address + (uint64_t)size > 0x100000000ull)
        return 0;

    return (void *)(uintptr_t)(uint32_t)physical_address;
}

static void hda_identity_unmap(
    void *virtual_address,
    uint32_t size)
{
    (void)virtual_address;
    (void)size;
}

static void hda_delay_1ms(void)
{
    uint16_t start;
    uint16_t now;

    start = pit_read_counter();

    for (;;)
    {
        now = pit_read_counter();

        if (pit_elapsed(start, now) >= 1000u)
            return;
    }
}

static bool hda_dma_buffer_is_usable(
    const DMA_BUFFER *buffer)
{
    uint64_t end;

    if (buffer == 0)
        return false;

    if (buffer->address == 0)
        return false;

    if (buffer->physical == 0)
        return false;

    if (buffer->size == 0)
        return false;

    /*
     * HDA currently programs CORBLBASE/RIRBLBASE with only
     * the lower 32 bits and writes the upper address registers
     * as zero.
     *
     * Therefore the entire DMA buffer must remain below 4 GiB.
     *
     * DMA_BUFFER.physical is uint32_t, so the starting address
     * is already guaranteed to be below 4 GiB. We only need to
     * verify that the end of the allocation does not overflow
     * the 32-bit address space.
     */
    end =
    (uint64_t)buffer->physical +
    (uint64_t)buffer->size;

    if (end < (uint64_t)buffer->physical)
        return false;

    if (end > 0x100000000ull)
        return false;

    return true;
}

static bool hda_wait_gctl(
    uint32_t mask,
    bool set)
{
    uint32_t timeout;

    timeout = HDA_TIMEOUT_MS;

    while (timeout != 0)
    {
        uint32_t value;

        value = hda_read32(HDA_REG_GCTL);

        if (set)
        {
            if ((value & mask) == mask)
                return true;
        }
        else
        {
            if ((value & mask) == 0)
                return true;
        }

        hda_delay_1ms();
        --timeout;
    }

    return false;
}

static bool hda_is_controller(
    const PCI_DEVICE *pci)
{
    if (pci == 0)
        return false;

    if (pci->class_code != HDA_PCI_CLASS)
        return false;

    if (pci->subclass != HDA_PCI_SUBCLASS)
        return false;

    return true;
}

static bool hda_read_capabilities(void)
{
    uint16_t gcap;
    uint8_t version_major;
    uint8_t version_minor;

    uint16_t output_streams;
    uint16_t input_streams;
    uint16_t bidirectional_streams;

    uint8_t nsdo;

    if (g_hda.mmio == 0)
        return false;

    gcap = hda_read16(HDA_REG_GCAP);

    version_minor =
        hda_read8(HDA_REG_VMIN);

    version_major =
        hda_read8(HDA_REG_VMAJ);

    output_streams =
        (uint16_t)((gcap >> HDA_GCAP_OSS_SHIFT) &
                   HDA_GCAP_OSS_MASK);

    input_streams =
        (uint16_t)((gcap >> HDA_GCAP_ISS_SHIFT) &
                   HDA_GCAP_ISS_MASK);

    bidirectional_streams =
        (uint16_t)((gcap >> HDA_GCAP_BSS_SHIFT) &
                   HDA_GCAP_BSS_MASK);

    nsdo =
        (uint8_t)((gcap >> HDA_GCAP_NSDO_SHIFT) &
                  HDA_GCAP_NSDO_MASK);

    g_hda.gcap = gcap;

    g_hda.version_major = version_major;
    g_hda.version_minor = version_minor;

    g_hda.output_streams = output_streams;
    g_hda.input_streams = input_streams;
    g_hda.bidirectional_streams = bidirectional_streams;

    g_hda.number_of_serial_data_outputs = nsdo;

    g_hda.supports_64bit =
        (gcap & HDA_GCAP_64OK) != 0;

    return true;
}

static bool hda_reset_controller(void)
{
    uint32_t gctl;

    if (g_hda.mmio == 0)
        return false;

    gctl = hda_read32(HDA_REG_GCTL);

    gctl &= ~HDA_GCTL_CRST;

    hda_write32(
        HDA_REG_GCTL,
        gctl);

    if (!hda_wait_gctl(
        HDA_GCTL_CRST,
        false))
    {
        kprintf("HDA: controller failed to enter reset");

        return false;
    }

    hda_delay_1ms();

    gctl =
    hda_read32(HDA_REG_GCTL);

    gctl |= HDA_GCTL_CRST;

    hda_write32(
        HDA_REG_GCTL,
        gctl);

    if (!hda_wait_gctl(
        HDA_GCTL_CRST,
        true))
    {
        kprintf("HDA: controller failed to leave reset");

        return false;
    }

    hda_delay_1ms();

    return true;
}

static bool hda_select_ring_size(
    uint8_t capability,
    uint16_t *entry_count,
    uint8_t *encoding)
{
    if (entry_count == 0)
        return false;

    if (encoding == 0)
        return false;

    if (capability & 0x40u)
    {
        *entry_count = HDA_RING_SIZE_256;
        *encoding = 0x20u;
        return true;
    }

    if (capability & 0x20u)
    {
        *entry_count = HDA_RING_SIZE_16;
        *encoding = 0x10u;
        return true;
    }

    if (capability & 0x10u)
    {
        *entry_count = HDA_RING_SIZE_2;
        *encoding = 0x00u;
        return true;
    }

    return false;
}

static bool hda_wait_rirb_response(
    uint8_t codec,
    uint32_t *response)
{
    uint32_t timeout;

    if (response == 0)
        return false;

    timeout =
        HDA_TIMEOUT_MS;

    while (timeout != 0)
    {
        uint16_t hardware_pointer;

        hardware_pointer =
            (uint16_t)(
                hda_read16(HDA_REG_RIRBWP) &
                HDA_RIRB_POINTER_MASK);

        while (g_hda.rirb.response_pointer !=
               hardware_pointer)
        {
            uint16_t next_pointer;
            uint8_t *entry;
            uint32_t response_value;
            uint32_t response_ex;
            uint8_t response_codec;

            next_pointer =
                (uint16_t)(
                    (g_hda.rirb.response_pointer + 1u) &
                    g_hda.rirb.entry_mask);

            entry =
                (uint8_t *)g_hda.rirb.buffer.address +
                ((uint32_t)next_pointer *
                 HDA_RIRB_ENTRY_SIZE);

            response_value =
                (uint32_t)entry[0] |
                ((uint32_t)entry[1] << 8) |
                ((uint32_t)entry[2] << 16) |
                ((uint32_t)entry[3] << 24);

            response_ex =
                (uint32_t)entry[4] |
                ((uint32_t)entry[5] << 8) |
                ((uint32_t)entry[6] << 16) |
                ((uint32_t)entry[7] << 24);

            g_hda.rirb.response_pointer =
                next_pointer;

            response_codec =
                (uint8_t)(
                    response_ex &
                    HDA_RIRB_RESPONSE_EX_CODEC_MASK);

            if ((response_ex &
                 HDA_RIRB_RESPONSE_EX_UNSOLICITED) != 0)
            {
                continue;
            }

            if (response_codec != codec)
            {
                continue;
            }

            *response =
                response_value;

            return true;
        }

        hda_delay_1ms();

        --timeout;
    }

    kprintf(
        "HDA: timeout waiting for codec response");

    return false;
}

static bool hda_submit_verb(
    uint32_t command)
{
    uint16_t hardware_read_pointer;
    uint16_t next_pointer;
    uint8_t *entry;

    if ((hda_read8(HDA_REG_CORBCTL) &
        HDA_CORBCTL_RUN) == 0)
    {
        kprintf("[HDA: HDA_REG_CORBCTL) & HDA_CORBCTL_RUN) == 0]");
        return false;
    }


    /*
     * Read the hardware CORB read pointer before adding
     * another command.
     */
    hardware_read_pointer =
    (uint16_t)(
        hda_read16(HDA_REG_CORBRP) &
        HDA_CORB_POINTER_MASK);

    next_pointer =
    (uint16_t)(
        (g_hda.corb.write_pointer + 1u) &
        g_hda.corb.entry_mask);

    /*
     * The next entry must not be the entry currently being
     * consumed by the controller.
     */
    if (next_pointer == hardware_read_pointer)
    {
        kprintf("HDA: CORB is full");

        return false;
    }

    entry =
    (uint8_t *)g_hda.corb.buffer.address +
    ((uint32_t)next_pointer *
     HDA_CORB_ENTRY_SIZE);

    entry[0] =
    (uint8_t)(command & 0xFFu);

    entry[1] =
    (uint8_t)((command >> 8) & 0xFFu);

    entry[2] =
    (uint8_t)((command >> 16) & 0xFFu);

    entry[3] =
    (uint8_t)((command >> 24) & 0xFFu);

    /*
     * Publish the command by advancing CORBWP.
     */
    hda_write16(
        HDA_REG_CORBWP,
        next_pointer);

    /*
     * Verify that the controller accepted the new pointer.
     */
    if ((hda_read16(HDA_REG_CORBWP) &
         HDA_CORB_POINTER_MASK) !=
        next_pointer)
    {
        kprintf("HDA: CORBWP failed to advance");

        return false;
    }

    g_hda.corb.write_pointer =
    next_pointer;

    return true;
}

static bool hda_reset_corb_read_pointer(void)
{
    uint16_t value;

    /*
     * CORB DMA must be stopped before resetting CORBRP.
     */
    hda_write8(
        HDA_REG_CORBCTL,
        0);

    if ((hda_read8(HDA_REG_CORBCTL) &
         HDA_CORBCTL_RUN) != 0)
    {
        kprintf(
            "HDA: failed to stop CORB DMA before reset");

        return false;
    }

    /*
     * Request CORB read-pointer reset.
     */
    hda_write16(
        HDA_REG_CORBRP,
        HDA_CORBRP_RST);

    /*
     * Clear the reset request.
     *
     * QEMU does not reliably expose the reset bit as a
     * software-visible completion indication, so do not
     * wait for CORBRP bit 15 to become set here.
     */
    hda_write16(
        HDA_REG_CORBRP,
        0);

    /*
     * The actual CORB read pointer must be zero after reset.
     */
    value =
        hda_read16(HDA_REG_CORBRP);

    if ((value & HDA_CORB_POINTER_MASK) != 0)
    {
        kprintf(
            "HDA: CORBRP not zero after reset: %04X",
            (uint32_t)value);

        return false;
    }

    return true;
}

static bool hda_init_corb(void)
{
    uint16_t entries;
    uint8_t encoding;
    uint8_t capability;
    uint32_t address;

    capability =
    hda_read8(HDA_REG_CORBSIZE);

    if (!hda_select_ring_size(
        capability,
        &entries,
        &encoding))
    {
        kprintf("HDA: no supported CORB size");

        return false;
    }

    if (!dma_alloc(
        (uint32_t)entries * HDA_CORB_ENTRY_SIZE,
                   HDA_CORB_ALIGNMENT,
                   &g_hda.corb.buffer))
    {
        kprintf("HDA: CORB DMA allocation failed");

        return false;
    }

    if (!hda_dma_buffer_is_usable(
        &g_hda.corb.buffer))
    {
        kprintf("HDA: CORB DMA buffer is outside 32-bit address space");

        return false;
    }

    hda_zero(
        g_hda.corb.buffer.address,
        g_hda.corb.buffer.size);

    g_hda.corb.entry_count =
    entries;

    g_hda.corb.entry_mask =
    (uint16_t)(entries - 1u);

    g_hda.corb.write_pointer =
    0;

    /*
     * CORB must be stopped while its base, size and read
     * pointer are initialized.
     */
    hda_write8(
        HDA_REG_CORBCTL,
        0);

    if ((hda_read8(HDA_REG_CORBCTL) &
        HDA_CORBCTL_RUN) != 0)
    {
        kprintf("HDA: failed to stop CORB DMA");

        return false;
    }

    address =
    g_hda.corb.buffer.physical;

    /*
     * DMA is explicitly restricted to below 4 GiB in this
     * implementation, therefore the upper register is zero.
     */
    hda_write32(
        HDA_REG_CORBLBASE,
        address & 0xFFFFFF80u);

    hda_write32(
        HDA_REG_CORBUBASE,
        0);

    hda_write8(
        HDA_REG_CORBSIZE,
        encoding);

    hda_write16(
        HDA_REG_CORBWP,
        0);

    if (hda_read16(HDA_REG_CORBWP) != 0)
    {
        kprintf(
            "HDA: CORBWP failed to clear");

        return false;
    }

    if (!hda_reset_corb_read_pointer())
        return false;

    return true;
}

// NOTE: Linux has quite a bit of HDA-specific handling around controller reset, command submission, and responses.
static bool hda_reset_rirb_write_pointer(void)
{
    uint32_t timeout;
    uint16_t value;

    hda_write8(
        HDA_REG_RIRBCTL,
        0);

    if ((hda_read8(HDA_REG_RIRBCTL) &
         HDA_RIRBCTL_RUN) != 0)
    {
        kprintf(
            "HDA: failed to stop RIRB DMA before reset");

        return false;
    }

    hda_write16(
        HDA_REG_RIRBWP,
        HDA_RIRBWP_RST);

    timeout = HDA_TIMEOUT_MS;

    while (timeout != 0)
    {
        value =
            hda_read16(HDA_REG_RIRBWP);

        if ((value & HDA_RIRB_POINTER_MASK) == 0)
            break;

        hda_delay_1ms();

        --timeout;
    }

    if (timeout == 0)
    {
        kprintf(
            "HDA: RIRBWP reset did not complete: %04X",
            (uint32_t)hda_read16(HDA_REG_RIRBWP));

        return false;
    }

    hda_write16(
        HDA_REG_RIRBWP,
        0);

    value =
        hda_read16(HDA_REG_RIRBWP);

    if ((value & HDA_RIRB_POINTER_MASK) != 0)
    {
        kprintf(
            "HDA: RIRBWP not zero after reset: %04X",
            (uint32_t)value);

        return false;
    }

    return true;
}

static bool hda_init_rirb(void)
{
    uint16_t entries;
    uint8_t encoding;
    uint8_t capability;
    uint32_t address;

    capability =
    hda_read8(HDA_REG_RIRBSIZE);

    if (!hda_select_ring_size(
        capability,
        &entries,
        &encoding))
    {
        kprintf("HDA: no supported RIRB size");

        return false;
    }

    if (!dma_alloc(
        (uint32_t)entries * HDA_RIRB_ENTRY_SIZE,
                   HDA_RIRB_ALIGNMENT,
                   &g_hda.rirb.buffer))
    {
        kprintf("HDA: RIRB DMA allocation failed");

        return false;
    }

    if (!hda_dma_buffer_is_usable(
        &g_hda.rirb.buffer))
    {
        kprintf("HDA: RIRB DMA buffer is outside 32-bit address space");

        return false;
    }

    hda_zero(
        g_hda.rirb.buffer.address,
        g_hda.rirb.buffer.size);

    g_hda.rirb.entry_count =
    entries;

    g_hda.rirb.entry_mask =
    (uint16_t)(entries - 1u);

    g_hda.rirb.response_pointer =
    0;

    /*
     * RIRB must be stopped while its base, size and write
     * pointer are initialized.
     */
    hda_write8(
        HDA_REG_RIRBCTL,
        0);

    if ((hda_read8(HDA_REG_RIRBCTL) &
        HDA_RIRBCTL_RUN) != 0)
    {
        kprintf("HDA: failed to stop RIRB DMA");

        return false;
    }

    hda_write8(
        HDA_REG_RIRBSTS,
        HDA_RIRBSTS_MASK);

    address =
    g_hda.rirb.buffer.physical;

    /*
     * DMA is explicitly restricted to below 4 GiB.
     */
    hda_write32(
        HDA_REG_RIRBLBASE,
        address & 0xFFFFFF80u);

    hda_write32(
        HDA_REG_RIRBUBASE,
        0);

    hda_write8(
        HDA_REG_RIRBSIZE,
        encoding);

    if (!hda_reset_rirb_write_pointer())
        return false;

    /*
     * RIRB response interrupts are disabled because responses
     * are consumed by polling. Set the response interrupt count
     * to the largest useful value so the controller does not
     * generate an interrupt condition for normal responses.
     */
    hda_write16(    // ! WORKS for QEMU!
        HDA_REG_RINTCNT,
        255u);

    return true;
}

static bool hda_start_corb(void)
{
    uint8_t control;

    control =
    hda_read8(HDA_REG_CORBCTL);

    control |=
    HDA_CORBCTL_RUN;

    hda_write8(
        HDA_REG_CORBCTL,
        control);

    control =
    hda_read8(HDA_REG_CORBCTL);

    if ((control & HDA_CORBCTL_RUN) == 0)
    {
        kprintf("HDA: failed to start CORB DMA");

        return false;
    }

    return true;
}

static bool hda_start_rirb(void)
{
    uint8_t control;

    control =
    hda_read8(HDA_REG_RIRBCTL);

    control |=
    HDA_RIRBCTL_RUN;

    // We are polling the RIRB, so don't enable response interrupts yet.
    control &=
    (uint8_t)~HDA_RIRBCTL_RINTCTL;

    hda_write8(
        HDA_REG_RIRBCTL,
        control);

    control =
    hda_read8(HDA_REG_RIRBCTL);

    if ((control & HDA_RIRBCTL_RUN) == 0)
    {
        kprintf(
            "HDA: failed to start RIRB DMA");

        return false;
    }

    return true;
}

// TODO The HDA specification explicitly requires the CORB/RIRB RUN bits and all stream RUN bits to be verified 0 before asserting CRST.
static bool hda_controller_start(void)
{
    uint8_t control;

    control =
        hda_read8(HDA_REG_CORBCTL);

    control &=
        (uint8_t)~HDA_CORBCTL_RUN;

    hda_write8(
        HDA_REG_CORBCTL,
        control);

    if ((hda_read8(HDA_REG_CORBCTL) &
         HDA_CORBCTL_RUN) != 0)
    {
        kprintf("HDA: CORB DMA still running before controller reset");

        return false;
    }

    control =
        hda_read8(HDA_REG_RIRBCTL);

    control &=
        (uint8_t)~HDA_RIRBCTL_RUN;

    hda_write8(
        HDA_REG_RIRBCTL,
        control);

    if ((hda_read8(HDA_REG_RIRBCTL) &
         HDA_RIRBCTL_RUN) != 0)
    {
        kprintf("HDA: RIRB DMA still running before controller reset");

        return false;
    }

    if (!hda_reset_controller())
        return false;

    g_hda.codec_state =
        hda_read16(HDA_REG_STATESTS);

    g_hda.codec_mask =
        g_hda.codec_state & HDA_CODEC_MASK;

    if (g_hda.codec_state != 0)
    {
        hda_write16(
            HDA_REG_STATESTS,
            g_hda.codec_state);
    }

    if (g_hda.codec_mask == 0)
    {
        kprintf("[HDA: no codec detected]");

        return false;
    }

    if (!hda_init_corb())
        return false;

    if (!hda_init_rirb())
        return false;

    g_hda.rirb.response_pointer =
    0;

    g_hda.corb.write_pointer =
    0;

    if (!hda_start_rirb())
        return false;

    if (!hda_start_corb())
        return false;

    return true;
}

// TODO Other codec vendors are rejected before their topology can be used -> change that!
// HACK more hardcoded targets...
bool hda_codec_is_target(
    uint32_t vendor_id)
{
    uint16_t vendor;
    uint16_t device;

    vendor = (uint16_t)(vendor_id >> 16);
    device = (uint16_t)(vendor_id & 0xFFFFu);

    if (vendor == HDA_TARGET_CODEC_VENDOR_REALTEK)
        return true;

    if (vendor == HDA_TARGET_CODEC_VENDOR_QEMU &&
        (device == HDA_TARGET_CODEC_DEVICE_QEMU_DUPLEX ||
        device == HDA_TARGET_CODEC_DEVICE_QEMU_HDA))
    {
        return true;
    }

    return false;
}
//HACK

static bool hda_probe_target_codec(
    uint8_t *codec_address,
    uint32_t *vendor_id
)
{
    uint8_t codec;
    uint32_t value;

    if (codec_address == 0)
        return false;

    if (vendor_id == 0)
        return false;

    if (!g_hda.initialized)
        return false;

    for (codec = 0;
         codec <= HDA_CODEC_MAX_ADDRESS;
    ++codec)
         {
             if ((g_hda.codec_mask &
                 (uint16_t)(1u << codec)) == 0)
             {
                 continue;
             }

             if (!hda_codec_get_parameter(
                 codec,
                 HDA_CODEC_ROOT_NODE,
                 HDA_CODEC_PARAM_VENDOR_ID,
                 &value))
             {
                 continue;
             }

             if (!hda_codec_is_target(value))
                 continue;

             *codec_address = codec;
             *vendor_id = value;

             return true;
         }

         return false;
}

static bool hda_select_target_codec(void)
{
    uint8_t codec;
    uint32_t vendor_id;

    if (!hda_probe_target_codec(
        &codec,
        &vendor_id))
    {
        //BUG! kprintf("_select_target_: !hda_probe_target_codec");
        return false;
    }

    g_hda.topology.valid =
        false;

    if (!hda_codec_enumerate(
        codec,
        &g_hda.topology))
    {
        kprintf("_select_target_: !hda_codec_enumerate");
        return false;
    }

    if (!hda_codec_discover_playback_path())
    {
        kprintf(
            "HDA: playback path not found");

        return false;
    }

    return true;
}

//BEGIN NEW CODE
/*
 * Try HDA controllers in PCI enumeration order.
 *
 * setup_pcm == false:
 *     Initialize the controller and discover a supported codec
 *     with a usable playback path.
 *
 * setup_pcm == true:
 *     Also initialize PCM. If PCM setup fails, shut this
 *     controller down and continue to the next PCI candidate.
 *
 * Only one controller is active at any time because this driver
 * still uses the single global g_hda instance.
 */
static bool hda_init_target_internal(
    PCI_MMIO_MAP map,
    PCI_MMIO_UNMAP unmap,
    bool setup_pcm)
{
    uint32_t count;
    uint32_t i;
    const PCI_DEVICE *device;

    /*
     * Mapping callbacks must be supplied as a pair, or both
     * omitted to use the existing identity-mapping fallback.
     */
    if ((map == 0) != (unmap == 0))
    {
        kprintf("HDA: invalid MMIO mapping callbacks");
        return false;
    }

    /*
     * If a controller is already active, reuse it rather than
     * attempting to initialize another controller concurrently.
     */
    if (g_hda.initialized)
    {
        if (!g_hda.available)
            return false;

        if (!setup_pcm)
            return true;

        if (g_hda.pcm.valid)
            return true;

        if (hda_pcm_setup())
            return true;

        kprintf("HDA: active controller PCM setup failed");
        hda_shutdown();
    }

    count = pci_get_device_count();

    for (i = 0; i < count; ++i)
    {
        device = pci_get_device(i);

        if (device == 0)
            continue;

        /*
         * Select by PCI class/subclass, not by a hardcoded
         * vendor/device allowlist.
         */
        if (!hda_is_controller(device))
            continue;

        /*
         * hda_init() performs controller initialization and
         * rejects controllers whose supported codec/playback
         * path cannot be discovered.
         *
         * It also cleans up its own failed initialization.
         */
        if (!hda_init(device, map, unmap))
        {
            //BUG! kprintf("HDA: controller initialization failed; trying next");
            continue;
        }

        /*
         * Preserve the existing init-only API when requested.
         */
        if (!setup_pcm)
            return true;

        /*
         * A controller is only selected for the complete audio
         * path if PCM setup succeeds too.
         */
        if (hda_pcm_setup())
            return true;

        kprintf("HDA: PCM setup failed; trying next controller");

        /*
         * Stop/unmap/disable this candidate before trying another.
         */
        hda_shutdown();
    }

    kprintf("HDA: no usable controller found");
    return false;
}


/*
 * Existing API: initialize a controller and discover its
 * supported codec/playback path, without setting up PCM.
 */
bool hda_init_target(
    PCI_MMIO_MAP map,
    PCI_MMIO_UNMAP unmap)
{
    return hda_init_target_internal(
        map,
        unmap,
        false);
}


/*
 * Full initialization API: find a controller that can also
 * complete PCM setup. This is the preferred entry point for
 * the kernel audio initialization path.
 */
bool hda_init_target_pcm(
    PCI_MMIO_MAP map,
    PCI_MMIO_UNMAP unmap)
{
    return hda_init_target_internal(
        map,
        unmap,
        true);
}
//END NEW CODE

// controller/codec accessors
const PCI_DEVICE *hda_get_controller(void)
{
    if (!g_hda.available)
        return 0;

    return g_hda.pci;
}

uint8_t hda_get_codec_address(void)
{
    if (!g_hda.available)
        return 0xFFu;

    return g_hda.topology.codec_address;
}

bool hda_get_target_codec(
    HDA_TARGET_CODEC *codec)
{
    if (codec == 0)
        return false;

    if (!g_hda.available)
        return false;

    if (!g_hda.topology.valid)
        return false;

    hda_zero(
        codec,
        sizeof(*codec));

    codec->valid = true;
    codec->codec_address =
        g_hda.topology.codec_address;

    codec->vendor_id =
        g_hda.topology.vendor_id;

    codec->vendor =
        (uint16_t)(
            g_hda.topology.vendor_id >> 16);

    codec->device =
        (uint16_t)(
            g_hda.topology.vendor_id & 0xFFFFu);

    codec->subsystem_id =
        g_hda.topology.subsystem_id;

    codec->revision_id =
        g_hda.topology.revision_id;

    codec->controller =
        g_hda.pci;

    // HDA_CONTROLLER owns the single topology instance.
    codec->topology = &g_hda.topology;

    return true;
}

// low-level "initialize this exact controller" API.
bool hda_init(
    const PCI_DEVICE *pci,
    PCI_MMIO_MAP map,
    PCI_MMIO_UNMAP unmap)
{
    const PCI_BAR *bar;
    uint32_t mmio_size;
    void *mapped;

    if (pci == 0)
    {
        kprintf("hda_init: pci == 0");
        return false;
    }

    if (g_hda.initialized)
    {
        kprintf("hda_init: g_hda.initialized");
        return false;
    }

    /*
     * Mapping callbacks must either both be supplied or both
     * be omitted. If omitted, the HDA driver uses its identity
     * mapping fallback.
     */
    if ((map == 0) != (unmap == 0))
    {
        kprintf("hda_init: (map == 0) != (unmap == 0)");
        return false;
    }

    if (!hda_is_controller(pci))
    {
        kprintf("hda_init: !hda_is_controller(pci)");
        return false;
    }

    bar =
    pci_get_bar(
        pci,
        HDA_BAR_INDEX);

    if (!pci_bar_is_usable(bar))
    {
        kprintf("hda_init: !pci_bar_is_usable(bar)");
        return false;
    }

    if (bar->is_io)
    {
        kprintf("hda_init: bar->is_io");
        return false;
    }

    if (bar->base > 0xFFFFFFFFull)
    {
        kprintf("hda_init: base > 0xFFFFFFFFull");
        return false;
    }

    if (bar->size > 0xFFFFFFFFull)
    {
        kprintf("hda_init: size > 0xFFFFFFFFull");
        return false;
    }

    mmio_size =
    (uint32_t)bar->size;

    if (mmio_size < HDA_MIN_MMIO_SIZE)
    {
        kprintf("hda_init: < HDA_MIN_MMIO_SIZE");
        return false;
    }

    hda_zero(
        &g_hda,
        sizeof(g_hda));

    g_hda.pci = pci;

    g_hda.mmio_size = mmio_size;

    pci_enable_memory(pci);
    pci_enable_bus_master(pci);

    if (map != 0)
    {
        mapped =
        map(
            bar->base,
            mmio_size);

        if (mapped == 0)
            goto fail;

        g_hda.mmio = (volatile uint8_t *)mapped;

        g_hda.unmap = unmap;

        g_hda.using_identity_map = false;
    }
    else
    {
        mapped =
        hda_identity_map(
            bar->base,
            mmio_size);

        if (mapped == 0)
            goto fail;

        g_hda.mmio =
        (volatile uint8_t *)mapped;

        g_hda.unmap =
        hda_identity_unmap;

        g_hda.using_identity_map = true;
    }

    g_hda.initialized = true;

    if (!hda_read_capabilities())
    {
        kprintf("HDA: read capabilities FAILED");
        goto fail;
    }

    if (!hda_controller_start())
    {
        kprintf("HDA: controller start FAILED");
        goto fail;
    }

    g_hda.available = true;

    if (!hda_select_target_codec())
    {
        //BUG! kprintf("HDA: target codec not found");
        goto fail;
    }

    g_enabled = true;

    return true;

    fail:

    hda_shutdown();

    return false;
}

// Forward declare
static uint32_t hda_stream_reg(
    uint32_t stream_base,
    uint32_t offset);

static bool hda_pcm_wait_run(
    uint32_t base,
    bool expected_running)
{
    uint32_t timeout;

    for (timeout = 0; timeout < HDA_TIMEOUT_MS; ++timeout)
    {
        uint32_t control;

        control = hda_read32(
            hda_stream_reg(
                base,
                HDA_STREAM_CTL1));

        if (((control & HDA_STREAM_CTL_RUN) != 0) == expected_running)
        {
            return true;
        }

        hda_delay_1ms();
    }

    return false;
}

// NOTE: DMA buffers aren't freed here; it cannot return the CORB/RIRB memory to the DMA allocator. its fine.
void hda_shutdown(void)
{
    if (g_hda.initialized &&
        g_hda.mmio != 0)
    {
        if (g_hda.pcm.valid)
        {
            uint32_t control;

            control =
                hda_read32(
                    hda_stream_reg(
                        g_hda.pcm.stream_base,
                        HDA_STREAM_CTL1));

            control &=
                ~HDA_STREAM_CTL_RUN;

            hda_write32(
                hda_stream_reg(
                    g_hda.pcm.stream_base,
                    HDA_STREAM_CTL1),
                control);
        }

        hda_write8(
            HDA_REG_CORBCTL,
            0);

        hda_write8(
            HDA_REG_RIRBCTL,
            0);
    }

    if (g_hda.mmio != 0 &&
        g_hda.unmap != 0)
    {
        g_hda.unmap(
            (void *)g_hda.mmio,
            g_hda.mmio_size);
    }

    if (g_hda.pci != 0)
    {
        pci_disable_bus_master(
            g_hda.pci);

        pci_disable_memory(
            g_hda.pci);
    }

    hda_zero(
        &g_hda,
        sizeof(g_hda));

    g_enabled = false;
    g_hda_audio_owner = HDA_AUDIO_OWNER_NONE;
}

bool hda_is_available(void)
{
    return g_hda.available;
}

void hda_set_enabled(bool enabled)
{
    g_enabled = enabled;
}

static bool hda_codec_verb_is_16bit(
    uint16_t verb)
{
    /*
     * Linux-style HDA verb encoding:
     *
     *   0x200 -> 4-bit verb 0x2 + 16-bit payload
     *   0x300 -> 4-bit verb 0x3 + 16-bit payload
     *   0x400 -> 4-bit verb 0x4 + 16-bit payload
     *   0x500 -> 4-bit verb 0x5 + 16-bit payload
     *
     * A 12-bit verb has the form 0x7xx or 0xFxx for
     * the extended verb spaces, while the normal 4-bit
     * verbs are represented by 0xX00.
     */
    if ((verb & 0xFFu) != 0)
        return false;

    switch ((uint16_t)(verb >> 8))
    {
        case 0x0:
        case 0x1:
        case 0x2:
        case 0x3:
        case 0x4:
        case 0x5:
        case 0x6:
        case 0x8:
        case 0x9:
        case 0xA:
        case 0xB:
        case 0xC:
        case 0xD:
        case 0xE:
            return true;

        /*
         * 0x7 and 0xF select the 12-bit extended
         * verb encoding.
         */
        case 0x7:
        case 0xF:
        default:
            return false;
    }
}

// public transport function
bool hda_send_verb(
    uint8_t codec,
    uint8_t node,
    uint16_t verb,
    uint16_t payload,
    uint32_t *response)
{
    uint32_t command;

    if (response == 0)
        return false;

    if (!g_hda.initialized ||
        !g_hda.available)
    {
        return false;
    }

    if (codec > HDA_CODEC_MAX_ADDRESS)
        return false;

    if (verb > 0x0FFFu)
        return false;

    /*
     * 12-bit HDA verb.
     *
     *   31:28 codec
     *   27:20 node
     *   19:8  verb
     *   7:0   payload
     *
     * For example:
     *
     *   GET_PARAMETER = 0xF00
     *   parameter     = 0x00
     *
     * produces:
     *
     *   codec << 28
     *   node  << 20
     *   0xF00 << 8
     *   0x00
     */
    if (verb == HDA_CODEC_VERB_GET_PARAMETER ||
        !hda_codec_verb_is_16bit(verb))
    {
        if (payload > 0xFFu)
            return false;

        command =
            ((uint32_t)codec << 28) |
            ((uint32_t)node  << 20) |
            ((uint32_t)verb  << 8)  |
            (uint32_t)payload;
    }
    else
    {
        uint8_t verb_id;

        verb_id =
            (uint8_t)(verb >> 8);

        if (verb_id > 0x0Fu)
            return false;

        command =
            ((uint32_t)codec << 28) |
            ((uint32_t)node  << 20) |
            ((uint32_t)verb_id << 16) |
            (uint32_t)payload;
    }

    if (!hda_submit_verb(command))
        return false;

    return hda_wait_rirb_response(
        codec,
        response);
}

bool hda_codec_get_parameter(
    uint8_t codec,
    uint8_t node,
    uint8_t parameter,
    uint32_t *response)
{
    return hda_send_verb(
        codec,
        node,
        HDA_CODEC_VERB_GET_PARAMETER,
        (uint16_t)parameter,
                         response);
}

// private topology helpers
static uint16_t hda_parameter_start_node(
    uint32_t value)
{
    return (uint16_t)((value >> 16) & 0xFFFFu);
}

static uint16_t hda_parameter_node_count(
    uint32_t value)
{
    return (uint16_t)(value & 0xFFFFu);
}

static uint8_t hda_widget_type(
    uint32_t caps)
{
    return (uint8_t)(
        (caps & HDA_CODEC_WCAP_TYPE_MASK) >>
        HDA_CODEC_WCAP_TYPE_SHIFT);
}

static bool hda_node_range_valid(
    uint16_t start,
    uint16_t count)
{
    uint32_t end;

    if (count == 0)
        return false;

    if (start > HDA_CODEC_MAX_NODE)
        return false;

    end =
    (uint32_t)start +
    (uint32_t)count;

    if (end > ((uint32_t)HDA_CODEC_MAX_NODE + 1u))
        return false;

    return true;
}

// node-count querying
static bool hda_codec_get_node_count(
    uint8_t codec,
    uint8_t node,
    uint16_t *start_node,
    uint16_t *node_count)
{
    uint32_t response;

    if (start_node == 0)
    {
        kprintf("_node_: Error 0");
        return false;
    }

    if (node_count == 0)
    {
        kprintf("_node_: Error 1");
        return false;
    }

    if (!hda_codec_get_parameter(
        codec,
        node,
        HDA_CODEC_PARAM_NODE_COUNT,
        &response))
    {
        kprintf("_node_: Error 2");
        return false;
    }

    *start_node =
    hda_parameter_start_node(response);

    *node_count =
    hda_parameter_node_count(response);

    if (!hda_node_range_valid(
        *start_node,
        *node_count))
    {
        kprintf("_node_: Error 3");
        return false;
    }

    return true;
}

static bool hda_codec_find_audio_function_group(
    const HDA_CODEC_TOPOLOGY *topology,
    uint8_t *function_group_index)
{
    uint8_t i;

    if (topology == 0)
        return false;

    if (function_group_index == 0)
        return false;

    for (i = 0;
         i < topology->function_group_count;
    ++i)
         {
             if (topology->function_groups[i].type ==
                 HDA_CODEC_FUNCTION_GROUP_AUDIO)
             {
                 *function_group_index = i;
                 return true;
             }
         }

         return false;
}

static bool hda_codec_enumerate_function_groups(
    uint8_t codec,
    HDA_CODEC_TOPOLOGY *topology)
{
    uint16_t start_node;
    uint16_t node_count;
    uint16_t i;

    if (topology == 0)
    {
        kprintf("_function_groups: Error 0");
        return false;
    }

    if (!hda_codec_get_node_count(
        codec,
        HDA_CODEC_ROOT_NODE,
        &start_node,
        &node_count))
    {
        kprintf("_function_groups: Error 1");
        return false;
    }

    topology->root_start_node =
        start_node;

    topology->root_node_count =
        node_count;

    topology->function_group_count =
        0;

    for (i = 0;
         i < node_count;
         ++i)
    {
        uint16_t node16;
        uint8_t node;
        uint32_t response;
        HDA_CODEC_FUNCTION_GROUP *group;

        node16 =
            (uint16_t)(
                start_node + i);

        if (node16 > HDA_CODEC_MAX_NODE)
        {
            kprintf("_function_groups: Error 2");
            return false;
        }

        node =
            (uint8_t)node16;

        if (topology->function_group_count >=
            HDA_CODEC_MAX_FUNCTION_GROUPS)
        {
            kprintf("_function_groups: Error 3");
            return false;
        }

        if (!hda_codec_get_parameter(
            codec,
            node,
            HDA_CODEC_PARAM_FUNCTION_GROUP,
            &response))
        {
            kprintf("_function_groups: Error 4");
            return false;
        }

        group =
            &topology->function_groups[
                topology->function_group_count];

        group->node =
            node;

        group->type =
            (uint8_t)(
                response &
                HDA_CODEC_FG_TYPE_MASK);

        group->capabilities =
            0;

        group->start_node =
            0;

        group->node_count =
            0;

        if (group->type ==
            HDA_CODEC_FUNCTION_GROUP_AUDIO)
        {
            if (!hda_codec_get_node_count(
                codec,
                node,
                &group->start_node,
                &group->node_count))
            {
                kprintf("_function_groups: Error 5");
                return false;
            }

            if (!hda_codec_get_parameter(
                codec,
                node,
                HDA_CODEC_PARAM_AUDIO_GROUP_CAPS,
                &group->capabilities))
            {
                kprintf("_function_groups: Error 6");
                return false;
            }
        }

        topology->function_group_count++;
    }

    if (!hda_codec_find_audio_function_group(
        topology,
        &topology->audio_function_group_index))
    {
        kprintf("_function_groups: Error 7");
        return false;
    }

    return true;
}

static bool hda_codec_add_connection(
    HDA_CODEC_WIDGET *widget,
    uint16_t *connection_count,
    uint16_t node)
{
    if (widget == 0)
        return false;

    if (connection_count == 0)
        return false;

    if (*connection_count >=
        HDA_CODEC_MAX_CONNECTIONS)
    {
        return false;
    }

    if (node > HDA_CODEC_MAX_NODE)
        return false;

    widget->connections[
        *connection_count].node =
        (uint8_t)node;

    widget->connections[
        *connection_count].value =
        (uint32_t)node;

    ++(*connection_count);

    return true;
}

static bool hda_codec_read_connection_list(
    uint8_t codec,
    HDA_CODEC_WIDGET *widget)
{
    uint32_t parameter;
    uint16_t connection_count;
    uint16_t entry_index;
    uint16_t previous_node;
    uint16_t shift;
    uint16_t entries_per_response;
    uint16_t node_mask;
    uint16_t range_mask;
    bool long_form;

    if (widget == 0)
        return false;

    widget->connection_count =
        0;

    widget->has_connections =
        false;

    if ((widget->widget_caps &
         HDA_CODEC_WCAP_CONNECTION_LIST) == 0)
    {
        return true;
    }

    if (!hda_codec_get_parameter(
        codec,
        widget->node,
        HDA_CODEC_PARAM_CONNECTION_LIST,
        &parameter))
    {
        return false;
    }

    widget->connection_parameter =
        parameter;

    connection_count =
        (uint16_t)(
            parameter &
            HDA_CODEC_CONNECTION_LENGTH_MASK);

    if (connection_count == 0)
        return true;

    /*
     * HDA connection-list length is 7 bits.
     */
    if (connection_count >
        HDA_CODEC_MAX_CONNECTIONS)
    {
        return false;
    }

    long_form =
        (parameter &
         HDA_CODEC_CONNECTION_LONG) != 0;

    if (long_form)
    {
        shift =
            16;

        entries_per_response =
            2;

        node_mask =
            HDA_CODEC_CONNECTION_LONG_MASK;

        range_mask =
            HDA_CODEC_CONNECTION_RANGE_LONG;
    }
    else
    {
        shift =
            8;

        entries_per_response =
            4;

        node_mask =
            HDA_CODEC_CONNECTION_SHORT_MASK;

        range_mask =
            HDA_CODEC_CONNECTION_RANGE_SHORT;
    }

    previous_node =
        0;

    for (entry_index = 0;
         entry_index < connection_count;
         entry_index =
             (uint16_t)(
                 entry_index +
                 entries_per_response))
    {
        uint32_t response;
        uint16_t slot;

        /*
         * The payload is the first entry index in this
         * response. HDA requires it to be aligned to
         * 4 entries for short form and 2 entries for
         * long form.
         */
        if (!hda_send_verb(
            codec,
            widget->node,
            HDA_CODEC_VERB_GET_CONNECTION_LIST,
            entry_index,
            &response))
        {
            return false;
        }

        for (slot = 0;
             slot < entries_per_response;
             ++slot)
        {
            uint16_t current_index;
            uint16_t raw_entry;
            uint16_t node;
            bool range;

            current_index =
                (uint16_t)(
                    entry_index + slot);

            if (current_index >=
                connection_count)
            {
                break;
            }

            raw_entry =
                (uint16_t)(
                    (response >>
                     (slot * shift)) &
                    0xFFFFu);

            node =
                (uint16_t)(
                    raw_entry &
                    node_mask);

            range =
                (raw_entry &
                 range_mask) != 0;

            if (node == 0)
                return false;

            if (node > HDA_CODEC_MAX_NODE)
                return false;

            if (range)
            {
                uint32_t n;

                if (previous_node == 0)
                    return false;

                if (node <= previous_node)
                    return false;

                for (n =
                     (uint32_t)previous_node + 1u;
                     n <= (uint32_t)node;
                     ++n)
                {
                    if (!hda_codec_add_connection(
                        widget,
                        &widget->connection_count,
                        (uint16_t)n))
                    {
                        return false;
                    }
                }
            }
            else
            {
                if (!hda_codec_add_connection(
                    widget,
                    &widget->connection_count,
                    node))
                {
                    return false;
                }
            }

            previous_node =
                node;
        }
    }

    widget->has_connections =
        widget->connection_count != 0;

    return true;
}

static bool hda_codec_enumerate_widget(
    uint8_t codec,
    uint8_t node,
    HDA_CODEC_WIDGET *widget)
{
    uint32_t response;

    if (widget == 0)
        return false;

    hda_zero(
        widget,
        sizeof(*widget));

    widget->node =
        node;

    if (!hda_codec_get_parameter(
        codec,
        node,
        HDA_CODEC_PARAM_WIDGET_CAPS,
        &widget->widget_caps))
    {
        return false;
    }

    widget->widget_type =
        hda_widget_type(
            widget->widget_caps);

    if (widget->widget_type ==
        HDA_CODEC_WIDGET_AUDIO_OUTPUT ||
        widget->widget_type ==
        HDA_CODEC_WIDGET_AUDIO_INPUT)
    {
        if (hda_codec_get_parameter(
            codec,
            node,
            HDA_CODEC_PARAM_PCM_RATES,
            &response))
        {
            widget->pcm_rates =
                response;

            widget->has_pcm_rates =
                true;
        }

        if (hda_codec_get_parameter(
            codec,
            node,
            HDA_CODEC_PARAM_FORMATS,
            &response))
        {
            widget->stream_formats =
                response;

            widget->has_stream_formats =
                true;
        }
    }

    if (widget->widget_type ==
        HDA_CODEC_WIDGET_PIN_COMPLEX)
    {
        if (hda_codec_get_parameter(
            codec,
            node,
            HDA_CODEC_PARAM_PIN_CAPS,
            &response))
        {
            widget->pin_caps =
                response;

            widget->has_pin_caps =
                true;
        }
    }

    if ((widget->widget_caps &
         HDA_CODEC_WCAP_INPUT_AMP) != 0)
    {
        if (hda_codec_get_parameter(
            codec,
            node,
            HDA_CODEC_PARAM_INPUT_AMP_CAPS,
            &response))
        {
            widget->input_amp_caps =
                response;

            widget->has_input_amp_caps =
                true;
        }
    }

    if ((widget->widget_caps &
         HDA_CODEC_WCAP_OUTPUT_AMP) != 0)
    {
        if (hda_codec_get_parameter(
            codec,
            node,
            HDA_CODEC_PARAM_OUTPUT_AMP_CAPS,
            &response))
        {
            widget->output_amp_caps =
                response;

            widget->has_output_amp_caps =
                true;
        }
    }

    if ((widget->widget_caps &
         HDA_CODEC_WCAP_POWER) != 0)
    {
        if (hda_codec_get_parameter(
            codec,
            node,
            HDA_CODEC_PARAM_POWER_STATES,
            &response))
        {
            widget->power_states =
                response;

            widget->has_power_states =
                true;
        }
    }

    if ((widget->widget_caps &
         HDA_CODEC_WCAP_PROCESSING) != 0)
    {
        if (hda_codec_get_parameter(
            codec,
            node,
            HDA_CODEC_PARAM_PROCESSING_CAPS,
            &response))
        {
            widget->processing_caps =
                response;

            widget->has_processing_caps =
                true;
        }
    }

    if (widget->widget_type ==
        HDA_CODEC_WIDGET_VOLUME_KNOB)
    {
        if (hda_codec_get_parameter(
            codec,
            node,
            HDA_CODEC_PARAM_VOLUME_CAPS,
            &response))
        {
            widget->volume_caps =
                response;

            widget->has_volume_caps =
                true;
        }
    }

    if ((widget->widget_caps &
         HDA_CODEC_WCAP_CONNECTION_LIST) != 0)
    {
        if (!hda_codec_read_connection_list(
            codec,
            widget))
        {
            return false;
        }
    }

    return true;
}

static bool hda_codec_enumerate_widgets(
    uint8_t codec,
    HDA_CODEC_TOPOLOGY *topology)
{
    HDA_CODEC_FUNCTION_GROUP *group;
    uint16_t i;

    if (topology == 0)
        return false;

    if (topology->audio_function_group_index >=
        topology->function_group_count)
    {
        return false;
    }

    group =
        &topology->function_groups[
            topology->audio_function_group_index];

    if (group->type !=
        HDA_CODEC_FUNCTION_GROUP_AUDIO)
    {
        return false;
    }

    topology->widget_count =
        0;

    for (i = 0;
         i < group->node_count;
         ++i)
    {
        uint16_t node16;
        uint8_t node;

        node16 =
            (uint16_t)(
                group->start_node + i);

        if (node16 > HDA_CODEC_MAX_NODE)
            return false;

        node =
            (uint8_t)node16;

        if (topology->widget_count >=
            HDA_CODEC_MAX_WIDGETS)
        {
            return false;
        }

        if (!hda_codec_enumerate_widget(
            codec,
            node,
            &topology->widgets[
                topology->widget_count]))
        {
            return false;
        }

        ++topology->widget_count;
    }

    return true;
}

// Forward declare
static bool hda_codec_discover_pins(
    uint8_t codec,
    HDA_CODEC_TOPOLOGY *topology);

bool hda_codec_enumerate(
    uint8_t codec,
    HDA_CODEC_TOPOLOGY *topology)
{
    if (topology == 0)
    {
        kprintf("_enumerate: topology == 0");
        return false;
    }

    hda_zero(
        topology,
        sizeof(*topology));

    if (!g_hda.initialized)
    {
        kprintf("_enumerate: !g_hda.initialized");
        return false;
    }

    if (codec > HDA_CODEC_MAX_ADDRESS)
    {
        kprintf("_enumerate: > HDA_CODEC_MAX_ADDRESS");
        return false;
    }

    if ((g_hda.codec_mask &
         (uint16_t)(1u << codec)) == 0)
    {
        kprintf("_enumerate: (1u << codec)");
        return false;
    }

    topology->codec_address =
        codec;

    if (!hda_codec_get_parameter(
        codec,
        HDA_CODEC_ROOT_NODE,
        HDA_CODEC_PARAM_VENDOR_ID,
        &topology->vendor_id))
    {
        kprintf("_enumerate: &topology->vendor_id");
        return false;
    }

    if (!hda_codec_get_parameter(
        codec,
        HDA_CODEC_ROOT_NODE,
        HDA_CODEC_PARAM_SUBSYSTEM_ID,
        &topology->subsystem_id))
    {
        kprintf("_enumerate: &topology->subsystem_id");
        return false;
    }

    if (!hda_codec_get_parameter(
        codec,
        HDA_CODEC_ROOT_NODE,
        HDA_CODEC_PARAM_REVISION_ID,
        &topology->revision_id))
    {
        kprintf("_enumerate: &topology->revision_id");
        return false;
    }

    if (!hda_codec_enumerate_function_groups(
        codec,
        topology))
    {
        kprintf("_enumerate: !hda_codec_enumerate_function_groups");
        return false;
    }

    if (!hda_codec_enumerate_widgets(
        codec,
        topology))
    {
        kprintf("_enumerate: !hda_codec_enumerate_widgets");
        return false;
    }

    if (!hda_codec_discover_pins(
        codec,
        topology))
    {
        kprintf("_enumerate: !hda_codec_discover_pins");
        return false;
    }

    topology->valid =
        true;

    return true;
}

// topology accessors
const HDA_CODEC_TOPOLOGY *hda_codec_get_topology(void)
{
    if (!g_hda.available)
        return 0;

    if (!g_hda.topology.valid)
        return 0;

    return &g_hda.topology;
}

const HDA_CODEC_WIDGET *hda_codec_find_widget(
    uint8_t node)
{
    uint16_t i;

    if (!g_hda.topology.valid)
        return 0;

    for (i = 0;
         i < g_hda.topology.widget_count;
    ++i)
         {
             if (g_hda.topology.widgets[i].node ==
                 node)
             {
                 return
                 &g_hda.topology.widgets[i];
             }
         }

         return 0;
}

const HDA_CODEC_WIDGET *hda_codec_find_widget_type(
    uint8_t widget_type)
{
    uint16_t i;

    if (!g_hda.topology.valid)
        return 0;

    for (i = 0;
         i < g_hda.topology.widget_count;
    ++i)
         {
             if (g_hda.topology.widgets[i].widget_type ==
                 widget_type)
             {
                 return
                 &g_hda.topology.widgets[i];
             }
         }

         return 0;
}

// pin discovery helpers
static uint8_t hda_codec_pin_default_device(
    uint32_t value)
{
    return (uint8_t)(
        (value &
        HDA_CODEC_PIN_DEFAULT_DEVICE_MASK) >>
        HDA_CODEC_PIN_DEFAULT_DEVICE_SHIFT);
}

static uint8_t hda_codec_pin_default_location(
    uint32_t value)
{
    return (uint8_t)(
        (value &
        HDA_CODEC_PIN_DEFAULT_LOCATION_MASK) >>
        HDA_CODEC_PIN_DEFAULT_LOCATION_SHIFT);
}

static uint8_t hda_codec_pin_default_connectivity(
    uint32_t value)
{
    return (uint8_t)(
        (value &
        HDA_CODEC_PIN_DEFAULT_CONNECTIVITY_MASK) >>
        HDA_CODEC_PIN_DEFAULT_CONNECTIVITY_SHIFT);
}

static uint8_t hda_codec_pin_default_association(
    uint32_t value)
{
    return (uint8_t)(
        (value &
        HDA_CODEC_PIN_DEFAULT_ASSOCIATION_MASK) >>
        HDA_CODEC_PIN_DEFAULT_ASSOCIATION_SHIFT);
}

static uint8_t hda_codec_pin_default_sequence(
    uint32_t value)
{
    return (uint8_t)(
        (value &
        HDA_CODEC_PIN_DEFAULT_SEQUENCE_MASK) >>
        HDA_CODEC_PIN_DEFAULT_SEQUENCE_SHIFT);
}

static bool hda_codec_pin_is_playback_candidate(
    const HDA_CODEC_PIN *pin)
{
    if (pin == 0)
        return false;

    if (!pin->valid)
        return false;

    if (!pin->output_capable)
        return false;

    if (pin->default_connectivity ==
        HDA_CODEC_PIN_CONNECTIVITY_NONE)
    {
        return false;
    }

    if (pin->default_device ==
        HDA_CODEC_PIN_DEVICE_LINE_OUT)
    {
        return true;
    }

    if (pin->default_device ==
        HDA_CODEC_PIN_DEVICE_SPEAKER)
    {
        return true;
    }

    if (pin->default_device ==
        HDA_CODEC_PIN_DEVICE_HEADPHONE)
    {
        return true;
    }

    if (pin->default_device ==
        HDA_CODEC_PIN_DEVICE_SPDIF_OUT)
    {
        return true;
    }

    if (pin->default_device ==
        HDA_CODEC_PIN_DEVICE_DIGITAL_OTHER_OUT)
    {
        return true;
    }

    return false;
}

static bool hda_codec_discover_pins(
    uint8_t codec,
    HDA_CODEC_TOPOLOGY *topology)
{
    uint16_t i;

    if (topology == 0)
        return false;

    topology->pin_count =
    0;

    for (i = 0; i < topology->widget_count; ++i)
    {
        const HDA_CODEC_WIDGET *widget;
        HDA_CODEC_PIN *pin;
        uint32_t response;
        uint32_t pin_control;

        widget =
        &topology->widgets[i];

        if (widget->widget_type !=
            HDA_CODEC_WIDGET_PIN_COMPLEX)
        {
            continue;
        }

        if (!widget->has_pin_caps)
            continue;

        if (topology->pin_count >=
            HDA_CODEC_MAX_PLAYBACK_PINS)
        {
            return false;
        }

        pin =
        &topology->pins[
            topology->pin_count];

            hda_zero(
                pin,
                sizeof(*pin));

            pin->node =
            widget->node;

            pin->pin_caps =
            widget->pin_caps;

            pin->output_capable =
            (widget->pin_caps &
            HDA_CODEC_PINCAP_OUTPUT) != 0;

            pin->input_capable =
            (widget->pin_caps &
            HDA_CODEC_PINCAP_INPUT) != 0;

            pin->headphone_capable =
            (widget->pin_caps &
            HDA_CODEC_PINCAP_HEADPHONE_DRIVE) != 0;

            pin->presence_detect_capable =
            (widget->pin_caps &
            HDA_CODEC_PINCAP_PRESENCE_DETECT) != 0;

            pin->digital =
            (widget->pin_caps &
            (HDA_CODEC_PINCAP_HDMI |
            HDA_CODEC_PINCAP_DP)) != 0;

            /*
             * Cache the current pin widget control.
             *
             * This is intentionally read during topology
             * discovery so later playback configuration can
             * modify the control without needing to rediscover
             * the pin.
             */
            if (hda_send_verb(
                codec,
                widget->node,
                HDA_CODEC_VERB_GET_PIN_WIDGET_CONTROL,
                0,
                &pin_control))
            {
                pin->pin_control =
                pin_control;

                pin->pin_control_valid =
                true;
            }

            /*
             * Read the pin default configuration.
             *
             * A pin without a readable default configuration
             * cannot be used reliably for playback discovery.
             */
            if (!hda_send_verb(
                codec,
                widget->node,
                HDA_CODEC_VERB_GET_PIN_CONFIGURATION,
                0,
                &response))
            {
                continue;
            }

            pin->default_config =
            response;

            pin->default_device =
            hda_codec_pin_default_device(
                response);

            pin->default_location =
            hda_codec_pin_default_location(
                response);

            pin->default_connectivity =
            hda_codec_pin_default_connectivity(
                response);

            pin->association =
            hda_codec_pin_default_association(
                response);

            pin->sequence =
            hda_codec_pin_default_sequence(
                response);

            pin->valid =
            true;

            ++topology->pin_count;
    }

    return true;
}

static int hda_codec_pin_priority(
    const HDA_CODEC_PIN *pin)
{
    if (pin == 0)
        return 1000;

    if (!pin->output_capable)
        return 1000;

    if (pin->default_connectivity ==
        HDA_CODEC_PIN_CONNECTIVITY_NONE)
    {
        return 1000;
    }

    switch (pin->default_device)
    {
        case HDA_CODEC_PIN_DEVICE_LINE_OUT:
            return 0;

        case HDA_CODEC_PIN_DEVICE_SPEAKER:
            return 1;

        case HDA_CODEC_PIN_DEVICE_HEADPHONE:
            return 2;

        case HDA_CODEC_PIN_DEVICE_SPDIF_OUT:
            return 3;

        case HDA_CODEC_PIN_DEVICE_DIGITAL_OTHER_OUT:
            return 4;

        default:
            return 10;
    }
}

// public accessors
uint16_t hda_codec_get_pin_count(void)
{
    if (!g_hda.topology.valid)
        return 0;

    return g_hda.topology.pin_count;
}

const HDA_CODEC_PIN *hda_codec_get_pin(
    uint16_t index)
{
    if (!g_hda.topology.valid)
        return 0;

    if (index >= g_hda.topology.pin_count)
        return 0;

    return
        &g_hda.topology.pins[index];
}

const HDA_CODEC_PIN *hda_codec_find_pin(
    uint8_t node)
{
    uint16_t i;

    if (!g_hda.topology.valid)
        return 0;

    for (i = 0;
         i < g_hda.topology.pin_count;
         ++i)
    {
        if (g_hda.topology.pins[i].node ==
            node)
        {
            return
                &g_hda.topology.pins[i];
        }
    }

    return 0;
}

const HDA_CODEC_PIN *hda_codec_find_playback_pin(void)
{
    const HDA_CODEC_PIN *result;
    int result_priority;
    uint16_t i;

    if (!g_hda.topology.valid)
        return 0;

    result =
        0;

    result_priority =
        1000;

    for (i = 0;
         i < g_hda.topology.pin_count;
         ++i)
    {
        const HDA_CODEC_PIN *pin;
        int priority;

        pin =
            &g_hda.topology.pins[i];

        if (!hda_codec_pin_is_playback_candidate(
            pin))
        {
            continue;
        }

        priority =
            hda_codec_pin_priority(
                pin);

        if (priority < result_priority)
        {
            result =
                pin;

            result_priority =
                priority;
        }
    }

    return result;
}

// playback-path discovery
static bool hda_codec_path_contains(
    const HDA_CODEC_PLAYBACK_PATH *path,
    uint8_t node)
{
    uint16_t i;

    if (path == 0)
        return false;

    for (i = 0;
         i < path->node_count;
         ++i)
    {
        if (path->nodes[i] == node)
            return true;
    }

    return false;
}

static bool hda_codec_find_playback_path_recursive(
    uint8_t node,
    HDA_CODEC_PLAYBACK_PATH *path)
{
    const HDA_CODEC_WIDGET *widget;
    uint16_t i;

    if (path == 0)
        return false;

    if (path->node_count >=
        HDA_CODEC_MAX_PLAYBACK_PATH_NODES)
    {
        return false;
    }

    if (hda_codec_path_contains(
        path,
        node))
    {
        return false;
    }

    path->nodes[
        path->node_count++] =
        node;

    widget =
        hda_codec_find_widget(
            node);

    if (widget == 0)
    {
        --path->node_count;
        return false;
    }

    if (widget->widget_type ==
        HDA_CODEC_WIDGET_AUDIO_OUTPUT)
    {
        path->converter_node =
            node;

        return true;
    }

    if (!widget->has_connections ||
        widget->connection_count == 0)
    {
        --path->node_count;
        return false;
    }

    for (i = 0;
         i < widget->connection_count;
         ++i)
    {
        uint8_t next_node;

        next_node =
            widget->connections[i].node;

        if (hda_codec_find_playback_path_recursive(
            next_node,
            path))
        {
            return true;
        }
    }

    --path->node_count;

    return false;
}

// public function
bool hda_codec_find_playback_path(
    uint8_t pin_node,
    HDA_CODEC_PLAYBACK_PATH *path)
{
    const HDA_CODEC_PIN *pin;

    if (path == 0)
        return false;

    hda_zero(
        path,
        sizeof(*path));

    if (!g_hda.topology.valid)
        return false;

    pin =
        hda_codec_find_pin(
            pin_node);

    if (pin == 0)
        return false;

    if (!hda_codec_pin_is_playback_candidate(
        pin))
    {
        return false;
    }

    path->pin_node =
        pin_node;

    if (!hda_codec_find_playback_path_recursive(
        pin_node,
        path))
    {
        hda_zero(
            path,
            sizeof(*path));

        return false;
    }

    path->valid =
        true;

    return true;
}

bool hda_codec_discover_playback_path(void)
{
    const HDA_CODEC_PIN *pin;

    hda_zero(
        &g_hda.topology.playback_path,
        sizeof(g_hda.topology.playback_path));

    if (!g_hda.topology.valid)
    {
        kprintf("_path: ERROR 0");
        return false;
    }

    pin = hda_codec_find_playback_pin();

    if (pin == 0)
    {
        kprintf("_path: ERROR 1");
        return false;
    }

    if (!hda_codec_find_playback_path(
        pin->node,
        &g_hda.topology.playback_path))
    {
        kprintf("_path: ERROR 2");
        return false;
    }

    return true;
}

const HDA_CODEC_PLAYBACK_PATH *
hda_codec_get_playback_path(void)
{
    if (!g_hda.topology.valid)
        return 0;

    if (!g_hda.topology.playback_path.valid)
        return 0;

    return
        &g_hda.topology.playback_path;
}

// PCM/stream setup
static uint32_t hda_output_stream_base(
    uint8_t stream_index)
{
    uint32_t base;

    if (stream_index >= g_hda.output_streams)
        return 0;

    base =
        HDA_REG_STREAM_BASE +
        ((uint32_t)g_hda.input_streams *
         HDA_REG_STREAM_DESCRIPTOR_SIZE);

    base +=
        ((uint32_t)stream_index *
         HDA_REG_STREAM_DESCRIPTOR_SIZE);

    return base;
}

static uint32_t hda_stream_reg(
    uint32_t stream_base,
    uint32_t offset)
{
    return stream_base + offset;
}

// Buffer Descriptor List (BDL) helpers
static HDA_BDL_ENTRY *hda_pcm_bdl_entries(void)
{
    if (!g_hda.pcm.bdl.address)
        return 0;

    return
        (HDA_BDL_ENTRY *)g_hda.pcm.bdl.address;
}

static bool hda_pcm_validate_dma_buffer(
    const DMA_BUFFER *buffer)
{
    if (!hda_dma_buffer_is_usable(buffer))
        return false;

    if ((buffer->physical & 0x7Fu) != 0)
        return false;

    return true;
}

/*
NOTE:
The BDL entries are 16 bytes each:

DWORD 0  physical address low
DWORD 1  physical address high
DWORD 2  buffer length
DWORD 3  flags
*/
static bool hda_pcm_build_bdl(void)
{
    HDA_BDL_ENTRY *entries;
    uint32_t half_size;

    entries =
        hda_pcm_bdl_entries();

    if (entries == 0)
        return false;

    if (HDA_PCM_BDL_ENTRIES != 2u)
        return false;

    if (g_hda.pcm.buffer_size == 0)
        return false;

    if (g_hda.pcm.frame_bytes == 0)
        return false;

    if ((g_hda.pcm.buffer_size & 1u) != 0)
        return false;

    half_size =
        g_hda.pcm.buffer_size / 2u;

    if (half_size == 0)
        return false;

    if ((half_size %
         g_hda.pcm.frame_bytes) != 0)
    {
        return false;
    }

    hda_zero(
        entries,
        g_hda.pcm.bdl.size);

    entries[0].address_low =
        g_hda.pcm.buffer.physical;

    entries[0].address_high =
        0;

    entries[0].length =
        half_size;

    entries[0].flags =
        HDA_BDL_FLAG_IOC;

    entries[1].address_low =
        g_hda.pcm.buffer.physical +
        half_size;

    entries[1].address_high =
        0;

    entries[1].length =
        half_size;

    entries[1].flags =
        HDA_BDL_FLAG_IOC;

    g_hda.pcm.half_size =
        half_size;

    g_hda.pcm.half_frames =
        half_size /
        g_hda.pcm.frame_bytes;

    return true;
}

// PCM format helpers
static bool hda_pcm_format_supported(
    uint32_t sample_rate,
    uint8_t channels,
    uint8_t bits_per_sample)
{
    if (sample_rate != HDA_PCM_SAMPLE_RATE_48000)
    {
        return false;
    }

    if (channels !=
        HDA_PCM_CHANNELS_STEREO)
    {
        return false;
    }

    if (bits_per_sample !=
        HDA_PCM_BITS_PER_SAMPLE_16)
    {
        return false;
    }

    return true;
}

// Find an available output stream; TODO once you support multiple clients, you want explicit stream ownership rather than probing the RUN bit.
static bool hda_pcm_select_stream(
    uint8_t *stream_index)
{
    uint8_t i;

    if (stream_index == 0)
        return false;

    if (g_hda.output_streams == 0)
        return false;

    for (i = 0;
         i < g_hda.output_streams;
         ++i)
    {
        uint32_t base;
        uint32_t control;

        base =
            hda_output_stream_base(i);

        if (base == 0)
            continue;

        control =
            hda_read32(
                hda_stream_reg(
                    base,
                    HDA_STREAM_CTL1));

        if ((control &
             HDA_STREAM_CTL_RUN) == 0)
        {
            *stream_index =
                i;

            return true;
        }
    }

    return false;
}

static bool hda_pcm_allocate_resources(void)
{
    uint32_t bdl_size;

    bdl_size =
        HDA_PCM_BDL_ENTRIES *
        sizeof(HDA_BDL_ENTRY);

    if (!dma_alloc(
        bdl_size,
        HDA_PCM_BDL_ALIGNMENT,
        &g_hda.pcm.bdl))
    {
        kprintf(
            "HDA: PCM BDL allocation failed");

        return false;
    }

    if (!hda_pcm_validate_dma_buffer(
        &g_hda.pcm.bdl))
    {
        kprintf(
            "HDA: PCM BDL DMA buffer invalid");

        return false;
    }

    if (!dma_alloc(
        HDA_PCM_BUFFER_SIZE,
        HDA_PCM_BUFFER_ALIGNMENT,
        &g_hda.pcm.buffer))
    {
        kprintf(
            "HDA: PCM buffer allocation failed");

        return false;
    }

    if (!hda_pcm_validate_dma_buffer(
        &g_hda.pcm.buffer))
    {
        kprintf(
            "HDA: PCM buffer DMA buffer invalid");

        return false;
    }

    hda_zero(
        g_hda.pcm.bdl.address,
        g_hda.pcm.bdl.size);

    hda_zero(
        g_hda.pcm.buffer.address,
        g_hda.pcm.buffer.size);

    return true;
}

static bool hda_pcm_program_stream(void)
{
    uint32_t base;
    uint32_t control;
    uint32_t bdl_address;

    base =
        g_hda.pcm.stream_base;

    if (base == 0)
        return false;

    control =
        hda_read32(
            hda_stream_reg(
                base,
                HDA_STREAM_CTL1));

    control &=
        ~HDA_STREAM_CTL_RUN;

    hda_write32(
        hda_stream_reg(
            base,
            HDA_STREAM_CTL1),
        control);

    if ((hda_read32(
        hda_stream_reg(
            base,
            HDA_STREAM_CTL1)) &
        HDA_STREAM_CTL_RUN) != 0)
    {
        kprintf(
            "HDA: output stream failed to stop");

        return false;
    }

    hda_write8(
        hda_stream_reg(
            base,
            HDA_STREAM_STATUS),
        0xFFu);

    hda_write32(
        hda_stream_reg(
            base,
            HDA_STREAM_LPIB),
        0);

    hda_write32(
        hda_stream_reg(
            base,
            HDA_STREAM_CBL),
        g_hda.pcm.buffer_size);

    hda_write8(
        hda_stream_reg(
            base,
            HDA_STREAM_LVI),
        HDA_PCM_BDL_ENTRIES - 1u);

    hda_write16(
        hda_stream_reg(
            base,
            HDA_STREAM_FORMAT),
        g_hda.pcm.format);

    bdl_address =
        g_hda.pcm.bdl.physical;

    hda_write32(
        hda_stream_reg(
            base,
            HDA_STREAM_BDPL),
        bdl_address & 0xFFFFFF80u);

    hda_write32(
        hda_stream_reg(
            base,
            HDA_STREAM_BDPU),
        0);

    control =
        hda_read32(
        hda_stream_reg(
        base,
        HDA_STREAM_CTL1));

    control &=
        ~(HDA_STREAM_CTL_STREAM_TAG_MASK |
        HDA_STREAM_CTL_RUN |
        HDA_STREAM_CTL_IOCE |
        HDA_STREAM_CTL_FEIE |
        HDA_STREAM_CTL_DEIE);

    control |=
        ((uint32_t)g_hda.pcm.stream_tag
        << HDA_STREAM_CTL_STREAM_TAG_SHIFT);

    hda_write32(
        hda_stream_reg(
            base,
            HDA_STREAM_CTL1),
            control);

    return true;
}

static bool hda_pcm_configure_converter(void)
{
    const HDA_CODEC_PLAYBACK_PATH *path;
    uint8_t codec;
    uint16_t i;
    uint8_t stream_channel;
    uint32_t response;

    path =
        hda_codec_get_playback_path();

    if (path == 0)
        return false;

    if (!path->valid)
        return false;

    if (path->converter_node == 0)
        return false;

    codec =
        g_hda.topology.codec_address;

    /*
     * Stream tag occupies bits 7:4.
     * Channel occupies bits 3:0.
     */
    if (g_hda.pcm.stream_tag == 0)
        return false;

    if (g_hda.pcm.stream_tag > 0x0Fu)
        return false;

    if (HDA_PCM_STREAM_CHANNEL > 0x0Fu)
        return false;

    stream_channel =
        (uint8_t)(
            ((uint8_t)g_hda.pcm.stream_tag << 4) |
            HDA_PCM_STREAM_CHANNEL);

    /*
     * Configure converter stream/channel.
     *
     * SET_CHANNEL_STREAMID is a 12-bit verb with an
     * 8-bit payload.
     */
    if (!hda_send_verb(
        codec,
        path->converter_node,
        HDA_CODEC_VERB_SET_STREAM_CHANNEL,
        stream_channel,
        &response))
    {
        return false;
    }

    /*
     * SET_STREAM_FORMAT is a 4-bit verb with a 16-bit
     * payload. This is why hda_send_verb() must support
     * both HDA verb formats.
     */
    if (!hda_send_verb(
        codec,
        path->converter_node,
        HDA_CODEC_VERB_SET_STREAM_FORMAT,
        (uint16_t)g_hda.pcm.format,
        &response))
    {
        return false;
    }

    /*
     * Put all widgets participating in the path into D0.
     *
     * This is deliberately done after the converter has
     * been identified but before the stream is started.
     */
    for (i = 0;
         i < path->node_count;
         ++i)
    {
        uint8_t node;
        const HDA_CODEC_WIDGET *widget;

        node =
            path->nodes[i];

        widget =
            hda_codec_find_widget(node);

        if (widget == 0)
            return false;

        if ((widget->widget_caps &
             HDA_CODEC_WCAP_POWER) == 0)
        {
            continue;
        }

        if (!hda_send_verb(
            codec,
            node,
            HDA_CODEC_VERB_SET_POWER_STATE,
            0,
            &response))
        {
            return false;
        }
    }

    return true;
}

static bool hda_codec_find_connection_index(
    const HDA_CODEC_WIDGET *widget,
    uint8_t node,
    uint16_t *connection_index)
{
    uint16_t i;

    if (widget == 0)
        return false;

    if (connection_index == 0)
        return false;

    if (!widget->has_connections)
        return false;

    for (i = 0;
         i < widget->connection_count;
         ++i)
    {
        if (widget->connections[i].node ==
            node)
        {
            /*
             * connection_count is bounded by
             * HDA_CODEC_MAX_CONNECTIONS, so the index
             * is normally very small.
             */
            *connection_index =
                i;

            return true;
        }
    }

    return false;
}

// amplifier helper functions
static uint8_t hda_codec_amp_offset(
    uint32_t capabilities)
{
    return (uint8_t)(
        (capabilities &
         HDA_CODEC_AMPCAP_OFFSET_MASK) >>
        HDA_CODEC_AMPCAP_OFFSET_SHIFT);
}

static uint8_t hda_codec_amp_num_steps(
    uint32_t capabilities)
{
    return (uint8_t)(
        (capabilities &
         HDA_CODEC_AMPCAP_NUM_STEPS_MASK) >>
        HDA_CODEC_AMPCAP_NUM_STEPS_SHIFT);
}

static bool hda_codec_amp_is_valid(
    uint32_t capabilities)
{
    uint8_t offset;
    uint8_t steps;

    offset =
        hda_codec_amp_offset(
            capabilities);

    steps =
        hda_codec_amp_num_steps(
            capabilities);

    /*
     * Offset represents the gain value
     * corresponding to 0 dB.
     *
     * It must be within the amplifier's
     * programmable range.
     */
    if (offset > steps)
        return false;

    return true;
}

static bool hda_codec_set_amplifier(
    uint8_t codec,
    uint8_t node,
    bool output,
    uint8_t index,
    uint32_t capabilities)
{
    uint16_t payload;
    uint8_t gain;
    uint32_t response;

    if (!hda_codec_amp_is_valid(
        capabilities))
    {
        kprintf("_codec_set_amplifier !hda_codec_amp_is_valid()");
        return false;
    }

    gain =
        hda_codec_amp_offset(
            capabilities);

    payload =
        0;

    if (output)
    {
        payload |=
            HDA_CODEC_AMP_PAYLOAD_OUTPUT;
    }
    else
    {
        payload |=
            HDA_CODEC_AMP_PAYLOAD_INPUT;

        payload |=
            ((uint16_t)(index & 0x0Fu)
             << HDA_CODEC_AMP_PAYLOAD_INDEX_SHIFT);
    }

    /*
     * Program both channels.
     *
     * If the widget is mono, HDA ignores
     * the unsupported channel selection.
     */
    payload |=
        HDA_CODEC_AMP_PAYLOAD_LEFT |
        HDA_CODEC_AMP_PAYLOAD_RIGHT;

    /*
     * Mute = 0.
     *
     * If the amplifier does not support
     * mute, this bit is ignored.
     */
    payload |=
        (uint16_t)gain &
        HDA_CODEC_AMP_PAYLOAD_GAIN_MASK;

    return hda_send_verb(
        codec,
        node,
        HDA_CODEC_VERB_SET_AMPLIFIER_GAIN,
        payload,
        &response);
}

static bool hda_codec_get_path_connection_index(
    const HDA_CODEC_PLAYBACK_PATH *path,
    uint16_t path_index,
    uint16_t *connection_index)
{
    const HDA_CODEC_WIDGET *widget;
    uint8_t node;
    uint8_t next_node;

    if (path == 0)
        return false;

    if (connection_index == 0)
        return false;

    if (path_index + 1u >=
        path->node_count)
    {
        return false;
    }

    node =
        path->nodes[path_index];

    next_node =
        path->nodes[path_index + 1u];

    widget =
        hda_codec_find_widget(
            node);

    if (widget == 0)
        return false;

    return hda_codec_find_connection_index(
        widget,
        next_node,
        connection_index);
}

static bool hda_pcm_configure_path(void)
{
    const HDA_CODEC_PLAYBACK_PATH *path;
    uint8_t codec;
    uint16_t i;

    path =
        hda_codec_get_playback_path();

    if (path == 0)
        return false;

    if (!path->valid)
        return false;

    if (path->node_count < 2u)
        return false;

    codec =
        g_hda.topology.codec_address;

    /*
     * Path is stored:
     *
     *   PIN -> ... -> CONVERTER
     *
     * Therefore every node except the final
     * converter may potentially need its
     * connection selected.
     */
    for (i = 0;
         i + 1u < path->node_count;
         ++i)
    {
        const HDA_CODEC_WIDGET *widget;
        uint16_t connection_index;
        uint32_t response;

        widget =
            hda_codec_find_widget(
                path->nodes[i]);

        if (widget == 0)
            return false;

        /*
         * Mixers do not select a single
         * connection. Their input amplifiers
         * are configured separately.
         */
        if (widget->widget_type ==
            HDA_CODEC_WIDGET_AUDIO_MIXER)
        {
            continue;
        }

        if (widget->widget_type !=
                HDA_CODEC_WIDGET_PIN_COMPLEX &&
            widget->widget_type !=
                HDA_CODEC_WIDGET_AUDIO_SELECTOR &&
            widget->widget_type !=
                HDA_CODEC_WIDGET_AUDIO_OUTPUT)
        {
            /*
             * Other widget types are not
             * automatically assumed to require
             * connection selection.
             */
            continue;
        }

        if (!widget->has_connections ||
            widget->connection_count == 0)
        {
            continue;
        }

        if (!hda_codec_get_path_connection_index(
            path,
            i,
            &connection_index))
        {
            return false;
        }

        if (connection_index > 0xFFu)
            return false;

        if (!hda_send_verb(
            codec,
            widget->node,
            HDA_CODEC_VERB_SET_CONNECTION_SELECT,
            (uint16_t)connection_index,
            &response))
        {
            return false;
        }
    }

    return true;
}

static bool hda_codec_set_input_amplifier(
    uint8_t codec,
    const HDA_CODEC_WIDGET *widget,
    uint8_t index)
{
    if (widget == 0)
    {
        kprintf("set_input_amplifier widget == 0");
        return false;
    }

    if ((widget->widget_caps &
         HDA_CODEC_WCAP_INPUT_AMP) == 0)
    {
        return true;
    }

    if (!widget->has_input_amp_caps)
    {
        kprintf("set_input_amplifier !widget->has_input_amp_caps");
        return false;
    }

    return hda_codec_set_amplifier(
        codec,
        widget->node,
        false,
        index,
        widget->input_amp_caps);
}


static bool hda_codec_set_output_amplifier(
    uint8_t codec,
    const HDA_CODEC_WIDGET *widget)
{
    if (widget == 0)
    {
        kprintf("set_output_amplifier widget == 0");
        return false;
    }

    if ((widget->widget_caps &
         HDA_CODEC_WCAP_OUTPUT_AMP) == 0)
    {
        return true;
    }

    if (!widget->has_output_amp_caps)
    {
        kprintf("set_output_amplifier !widget->has_output_amp_caps");
        return false;
    }

    return hda_codec_set_amplifier(
        codec,
        widget->node,
        true,
        0,
        widget->output_amp_caps);
}

static bool hda_pcm_configure_amplifiers(void)
{
    const HDA_CODEC_PLAYBACK_PATH *path;
    uint8_t codec;
    uint16_t i;

    path =
        hda_codec_get_playback_path();

    if (path == 0)
    {
        kprintf("_amplifiers path == 0");
        return false;
    }

    if (!path->valid)
    {
        kprintf("_amplifiers !path->valid");
        return false;
    }

    codec =
        g_hda.topology.codec_address;

    for (i = 0;
         i < path->node_count;
         ++i)
    {
        const HDA_CODEC_WIDGET *widget;
        uint16_t connection_index;

        widget =
            hda_codec_find_widget(
                path->nodes[i]);

        if (widget == 0)
        {
            kprintf("_amplifiers widget == 0");
            return false;
        }

        connection_index =
            0;

        if (i + 1u < path->node_count)
        {
            if (widget->has_connections)
            {
                if (!hda_codec_get_path_connection_index(
                    path,
                    i,
                    &connection_index))
                {
                    /*
                     * No path-specific input index.
                     * This is normal for widgets whose
                     * input amplifier is not indexed.
                     */
                    connection_index = 0;
                }
            }
        }

        if (!hda_codec_set_input_amplifier(
            codec,
            widget,
            (uint8_t)connection_index))
        {
            kprintf("_amplifiers !hda_codec_set_input_amplifier()");
            return false;
        }

        if (!hda_codec_set_output_amplifier(
            codec,
            widget))
        {
            kprintf("_amplifiers !hda_codec_set_output_amplifier()");
            return false;
        }
    }

    return true;
}

static bool hda_pcm_configure_eapd(void)
{
    const HDA_CODEC_PLAYBACK_PATH *path;
    const HDA_CODEC_PIN *pin;
    uint8_t codec;
    uint32_t response;
    uint8_t payload;

    path =
        hda_codec_get_playback_path();

    if (path == 0)
        return false;

    if (!path->valid)
        return false;

    pin =
        hda_codec_find_pin(
            path->pin_node);

    if (pin == 0)
        return false;

    codec =
        g_hda.topology.codec_address;

    /*
     * EAPD is optional.
     *
     * If the pin does not advertise EAPD
     * capability, there is nothing to configure.
     */
    if ((pin->pin_caps &
         HDA_CODEC_PINCAP_EAPD) == 0)
    {
        return true;
    }

    payload =
        HDA_CODEC_EAPD_ENABLE;

    return hda_send_verb(
        codec,
        pin->node,
        HDA_CODEC_VERB_SET_EAPD,
        payload,
        &response);
}

static bool hda_pcm_configure_pin(void)
{
    const HDA_CODEC_PLAYBACK_PATH *path;
    const HDA_CODEC_PIN *pin;
    uint8_t codec;
    uint8_t control;
    uint32_t response;

    path =
        hda_codec_get_playback_path();

    if (path == 0)
        return false;

    if (!path->valid)
        return false;

    pin =
        hda_codec_find_pin(
            path->pin_node);

    if (pin == 0)
        return false;

    codec =
        g_hda.topology.codec_address;

    control =
        0;

    /*
     * Enable the output path.
     */
    if (pin->output_capable)
    {
        control |=
            HDA_CODEC_PIN_CONTROL_OUT_ENABLE;
    }

    /*
     * Enable the low-impedance headphone
     * amplifier when the pin advertises
     * headphone capability.
     */
    if (pin->headphone_capable &&
        pin->default_device ==
        HDA_CODEC_PIN_DEVICE_HEADPHONE)
    {
        control |=
            HDA_CODEC_PIN_CONTROL_HP_ENABLE;
    }

    if (!hda_send_verb(
        codec,
        pin->node,
        HDA_CODEC_VERB_SET_PIN_WIDGET_CONTROL,
        control,
        &response))
    {
        return false;
    }

    return true;
}

static bool hda_pcm_configure(void)
{
    if (!hda_pcm_configure_converter())
    {
        kprintf("_configure !hda_pcm_configure_converter()");
        return false;
    }

    if (!hda_pcm_configure_path())
    {
        kprintf("_configure !hda_pcm_configure_path()");
        return false;
    }

    if (!hda_pcm_configure_amplifiers())
    {
        kprintf("_configure !hda_pcm_configure_amplifiers()");
        return false;
    }

    if (!hda_pcm_configure_pin())
    {
        kprintf("_configure !hda_pcm_configure_pin()");
        return false;
    }

    if (!hda_pcm_configure_eapd())
    {
        kprintf("_configure !hda_pcm_configure_eapd()");
        return false;
    }

    return true;
}

// PCM setup entry point
bool hda_pcm_setup(void)
{
    uint8_t stream_index;
    const HDA_CODEC_PLAYBACK_PATH *path;

    if (!g_hda.available)
    {
        kprintf("_pcm_setup !g_hda.available");
        return false;
    }

    if (!g_hda.topology.valid)
    {
        kprintf("_pcm_setup !g_hda.topology.valid");
        return false;
    }

    if (g_hda.pcm.valid)
    {
        kprintf("_pcm_setup g_hda.pcm.valid");
        return false;
    }

    path = hda_codec_get_playback_path();

    if (path == 0)
    {
        kprintf("_pcm_setup path == 0");
        return false;
    }

    if (!path->valid)
    {
        kprintf("_pcm_setup !path->valid");
        return false;
    }

    if (!hda_pcm_format_supported(
        HDA_PCM_SAMPLE_RATE_48000,
        HDA_PCM_CHANNELS_STEREO,
        HDA_PCM_BITS_PER_SAMPLE_16))
    {
        kprintf("_pcm_setup !hda_pcm_format_supported()");
        return false;
    }

    if (!hda_pcm_select_stream(
        &stream_index))
    {
        kprintf("_pcm_setup !hda_pcm_select_stream()");
        return false;
    }

    hda_zero(
        &g_hda.pcm,
        sizeof(g_hda.pcm));

    g_hda.pcm.stream_index = stream_index;

    g_hda.pcm.stream_tag = HDA_PCM_STREAM_TAG;

    g_hda.pcm.stream_channel = HDA_PCM_STREAM_CHANNEL;

    g_hda.pcm.codec_address = g_hda.topology.codec_address;

    g_hda.pcm.pin_node = path->pin_node;

    g_hda.pcm.converter_node = path->converter_node;

    g_hda.pcm.sample_rate = HDA_PCM_SAMPLE_RATE_48000;

    g_hda.pcm.channels = HDA_PCM_CHANNELS_STEREO;

    g_hda.pcm.bits_per_sample = HDA_PCM_BITS_PER_SAMPLE_16;

    g_hda.pcm.frame_bytes = HDA_PCM_FRAME_BYTES;

    g_hda.pcm.buffer_frames = HDA_PCM_BUFFER_FRAMES;

    g_hda.pcm.buffer_size = HDA_PCM_BUFFER_SIZE;

    g_hda.pcm.format = HDA_PCM_FORMAT_48K_16_STEREO;

    g_hda.pcm.stream_base =
        hda_output_stream_base(
            stream_index);

    if (g_hda.pcm.stream_base == 0)
    {
        kprintf("_pcm_setup stream_base == 0");
        goto fail;
    }

    if (!hda_pcm_allocate_resources())
    {
        kprintf("_pcm_setup !hda_pcm_allocate_resources()");
        goto fail;
    }

    if (!hda_pcm_build_bdl())
    {
        kprintf("_pcm_setup !hda_pcm_build_bdl()");
        goto fail;
    }

    if (!hda_pcm_program_stream())
    {
        kprintf("_pcm_setup !hda_pcm_program_stream()");
        goto fail;
    }

    if (!hda_pcm_configure())
    {
        kprintf("_pcm_setup !hda_pcm_configure()");
        goto fail;
    }

    g_hda.pcm.valid =
        true;

    g_hda.pcm.running =
        false;

    g_hda.pcm.refill_half =
        0;

    g_hda.pcm.last_position =
        0;

    g_hda.pcm.underrun_count =
        0;

    return true;

fail:

    hda_zero(
        &g_hda.pcm,
        sizeof(g_hda.pcm));

    kprintf("hda_pcm_setup FAILURE");

    return false;
}

static bool hda_pcm_fill_half(
    uint8_t half)
{
    int16_t *samples;

    if (!g_hda.pcm.valid)
        return false;

    if (half > 1u)
        return false;

    if (g_hda.pcm.fill_callback == 0)   return true;

    samples =
    (int16_t *)(
        (uint8_t *)g_hda.pcm.buffer.address +
        ((uint32_t)half *
        g_hda.pcm.half_size));

    g_hda.pcm.fill_callback(
        g_hda.pcm.fill_user_data,
        samples,
        g_hda.pcm.half_frames);

    return true;
}

//BEGIN NEW CODE
bool hda_pcm_start(void)
{
    uint32_t control;
    uint32_t base;

    if (!g_hda.pcm.valid)
        return false;

    if (g_hda.pcm.running)
        return true;

    base = g_hda.pcm.stream_base;

    // Stop the stream and wait for RUN to clear.
    control = hda_read32(hda_stream_reg(base, HDA_STREAM_CTL1));
    control &= ~HDA_STREAM_CTL_RUN;
    hda_write32(hda_stream_reg(base, HDA_STREAM_CTL1), control);

    if (!hda_pcm_wait_run(base, false)) {
        kprintf("HDA: timeout waiting for stream RUN to clear");
        g_hda.pcm.running = false;
        return false;
    }

    // Reset the playback position.
    hda_write32(hda_stream_reg(base, HDA_STREAM_LPIB), 0);

    g_hda.pcm.refill_half = 0;
    g_hda.pcm.last_position = 0;

    // Fill both halves of the DMA buffer before starting playback.
    if (!hda_pcm_fill_half(0) || !hda_pcm_fill_half(1))
        return false;

    // Start the stream and wait for RUN to set.
    control = hda_read32(hda_stream_reg(base, HDA_STREAM_CTL1));
    control |= HDA_STREAM_CTL_RUN;
    hda_write32(hda_stream_reg(base, HDA_STREAM_CTL1), control);

    if (!hda_pcm_wait_run(base, true)) {
        kprintf("HDA: timeout waiting for stream RUN to set");
        g_hda.pcm.running = false;
        return false;
    }

    g_hda.pcm.running = true;
    g_hda.pcm.refill_half = 0;
    g_hda.pcm.last_position = 0;

    return true;
}
//END NEW CODE

bool hda_pcm_stop(void)
{
    uint32_t control;
    uint32_t base;
    uint32_t timeout;

    if (!g_hda.pcm.valid)
        return false;

    base = g_hda.pcm.stream_base;

    control = hda_read32(
        hda_stream_reg(
            base,
            HDA_STREAM_CTL1));

    control &= ~HDA_STREAM_CTL_RUN;

    hda_write32(
        hda_stream_reg(
            base,
            HDA_STREAM_CTL1),
        control);

    for (timeout = 0; timeout < 1000000u; ++timeout)
    {
        control = hda_read32(
            hda_stream_reg(
                base,
                HDA_STREAM_CTL1));

        if ((control & HDA_STREAM_CTL_RUN) == 0)
            break;
    }

    if (control & HDA_STREAM_CTL_RUN)
    {
        kprintf("HDA: timeout waiting for PCM RUN to clear\n");
        return false;
    }

    g_hda.pcm.running = false;
    g_hda.pcm.refill_half = 0;
    g_hda.pcm.last_position = 0;

    return true;
}

// PCM accessors
bool hda_pcm_is_ready(void)
{
    return
    g_hda.available &&
    g_hda.pcm.valid;
}

bool hda_pcm_is_running(void)
{
    return
    g_hda.pcm.valid &&
    g_hda.pcm.running;
}

void *hda_pcm_get_buffer(void)
{
    if (!g_hda.pcm.valid)
        return 0;

    return g_hda.pcm.buffer.address;
}

uint32_t hda_pcm_get_buffer_size(void)
{
    if (!g_hda.pcm.valid)
        return 0;

    return g_hda.pcm.buffer_size;
}

uint32_t hda_pcm_get_buffer_frames(void)
{
    if (!g_hda.pcm.valid)
        return 0;

    return g_hda.pcm.buffer_frames;
}

uint32_t hda_pcm_get_frame_bytes(void)
{
    if (!g_hda.pcm.valid)
        return 0;

    return g_hda.pcm.frame_bytes;
}

uint32_t hda_pcm_get_position(void)
{
    if (!g_hda.pcm.valid)
        return 0;

    return
    hda_read32(
        hda_stream_reg(
            g_hda.pcm.stream_base,
            HDA_STREAM_LPIB));
}

const HDA_PCM_STREAM *hda_pcm_get_stream(void)
{
    if (!g_hda.pcm.valid)
        return 0;

    return &g_hda.pcm;
}

// Playback
bool hda_pcm_fill(
    const int16_t *samples,
    uint32_t frames)
{
    uint32_t bytes;
    uint32_t offset;

    if (!g_hda.pcm.valid)
        return false;

    if (samples == 0)
        return false;

    if (frames == 0)
        return false;

    if (frames > g_hda.pcm.buffer_frames)
        return false;

    bytes =
        frames *
        g_hda.pcm.frame_bytes;

    if (bytes > g_hda.pcm.buffer_size)
        return false;

    offset = 0; // TODO always writes the beginning of the DMA buffer?

    for (uint32_t i = 0; i < bytes; ++i)
    {
        ((uint8_t *)g_hda.pcm.buffer.address)[offset + i] =
            ((const uint8_t *)samples)[i];
    }

    return true;
}

// 📲 callback interface
bool hda_pcm_set_fill_callback(
    HDA_PCM_FILL_CALLBACK callback,
    void *user_data)
{
    if (!g_hda.pcm.valid)
        return false;

    if (g_hda.pcm.running)
        return false;

    g_hda.pcm.fill_callback =
        callback;

    g_hda.pcm.fill_user_data =
        user_data;

    return true;
}

// polled playback service
bool hda_pcm_service(void)
{
    uint32_t position;
    uint8_t current_half;
    uint8_t completed_half;

    if (!g_hda.pcm.valid)
        return false;

    if (!g_hda.pcm.running)
        return true;

    position = hda_read32(hda_stream_reg(g_hda.pcm.stream_base, HDA_STREAM_LPIB));


    if (position > g_hda.pcm.buffer_size)
    {
        g_hda.pcm.underrun_count++;
        return false;
    }
    /*
     * Some controllers can briefly report exactly CBL
     * at the wrap boundary before LPIB returns to zero.
     * Treat this as the start of the next buffer cycle.
     */
    if (position == g_hda.pcm.buffer_size)
        position = 0;


    current_half = (position < g_hda.pcm.half_size)
        ? 0u
        : 1u;

    if (current_half == g_hda.pcm.refill_half)
    {
        g_hda.pcm.last_position = position;
        return true;
    }

    completed_half = g_hda.pcm.refill_half;

    if (!hda_pcm_fill_half(completed_half))
    {
        g_hda.pcm.underrun_count++;
        return false;
    }

    g_hda.pcm.refill_half = current_half;
    g_hda.pcm.last_position = position;

    return true;
}

uint32_t hda_pcm_get_underruns(void)
{
    if (!g_hda.pcm.valid)
        return 0;

    return g_hda.pcm.underrun_count;
}

// diagnostic accessor
uint32_t hda_pcm_get_position_frames(void)
{
    uint32_t position;

    if (!g_hda.pcm.valid)
        return 0;

    position =
        hda_read32(
            hda_stream_reg(
                g_hda.pcm.stream_base,
                HDA_STREAM_LPIB));

    if (g_hda.pcm.frame_bytes == 0)
        return 0;

    return
        position /
        g_hda.pcm.frame_bytes;
}

// Ownership stuff
HDA_AUDIO_OWNER hda_audio_get_owner(void)
{
    return g_hda_audio_owner;
}

bool hda_audio_acquire(HDA_AUDIO_OWNER owner)
{
    if (owner == HDA_AUDIO_OWNER_NONE)
        return false;

    if (!hda_pcm_is_ready())
        return false;

    if (g_hda_audio_owner != HDA_AUDIO_OWNER_NONE &&
        g_hda_audio_owner != owner)
    {
        return false;
    }

    g_hda_audio_owner = owner;

    return true;
}

// NOTE:stops the stream, removes the callback, and releases the owner.
void hda_audio_release(HDA_AUDIO_OWNER owner)
{
    if (g_hda_audio_owner != owner)
        return;

    if (hda_pcm_is_running())
    {
        if (!hda_pcm_stop())
        {
            kprintf("HDA: release failed; keeping current owner\n");
            return;
        }
    }

    if (!hda_pcm_set_fill_callback(0, 0))
    {
        kprintf("HDA: release failed; could not clear callback\n");
        return;
    }

    g_hda_audio_owner = HDA_AUDIO_OWNER_NONE;
}

// NOTE: stops the current PCM stream, replaces its callback, and starts the stream again.
bool hda_audio_switch_owner(
    HDA_AUDIO_OWNER owner,
    HDA_PCM_FILL_CALLBACK callback,
    void *user_data)
{
    if (owner == HDA_AUDIO_OWNER_NONE)
        return false;

    if (callback == 0)
        return false;

    if (!hda_pcm_is_ready())
        return false;

    if (g_hda_audio_owner == owner &&
        hda_pcm_is_running())
    {
        return true;
    }

    if (hda_pcm_is_running())
    {
        if (!hda_pcm_stop())
        {
            kprintf("HDA: owner switch failed; PCM would not stop\n");
            return false;
        }
    }

    if (!hda_pcm_set_fill_callback(0, 0))
    {
        kprintf("HDA: owner switch failed; callback would not clear\n");
        return false;
    }

    g_hda_audio_owner = HDA_AUDIO_OWNER_NONE;

    if (!hda_pcm_set_fill_callback(callback, user_data))
        return false;

    if (!hda_pcm_start())
    {
        hda_pcm_set_fill_callback(0, 0);
        return false;
    }

    g_hda_audio_owner = owner;

    return true;
}
