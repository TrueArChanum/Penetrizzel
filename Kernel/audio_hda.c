
// audio_hda.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "RAM_map.h"
#include "audio.h"
#include "audio_backend.h"

#include "kprintf.h"
#include "HD_audio.h"

#include <stdint.h>
#include <stdbool.h>

// Configuration
#define AUDIO_HDA_MAX_ASSETS          64u
#define AUDIO_HDA_MAX_SFX_VOICES      16u

#define AUDIO_HDA_SAMPLE_RATE         48000u
#define AUDIO_HDA_CHANNELS            2u
#define AUDIO_HDA_BITS                16u

#define AUDIO_HDA_MAX_PATH_LENGTH     128u
#define AUDIO_HDA_MAX_NAME_LENGTH     64u

#define AUDIO_HDA_DEFAULT_VOLUME      255

//NOTE: RAM_AUDIO_BASE // 0x03000000u

static bool g_audio_blob_loaded = false;    // NOTE:  load only once & never reset.


// Utility
static uint32_t hda_rd32le(const uint8_t *p)
{
    return
    ((uint32_t)p[0])       |
    ((uint32_t)p[1] << 8)  |
    ((uint32_t)p[2] << 16) |
    ((uint32_t)p[3] << 24);
}

static bool hda_fourcc(
    const uint8_t *p,
    char a,
    char b,
    char c,
    char d)
{
    return
    p[0] == (uint8_t)a &&
    p[1] == (uint8_t)b &&
    p[2] == (uint8_t)c &&
    p[3] == (uint8_t)d;
}

static bool hda_str_equal(
    const char *a,
    const char *b)
{
    uint32_t i;

    if (!a || !b)
        return false;

    for (i = 0; ; ++i)
    {
        if (a[i] != b[i])
            return false;

        if (a[i] == '\0')
            return true;
    }
}


static void hda_memcpy(
    void *dst,
    const void *src,
    uint32_t size)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;

    while (size--)
        *d++ = *s++;
}


static void hda_memset(
    void *dst,
    uint8_t value,
    uint32_t size)
{
    uint8_t *d = (uint8_t *)dst;

    while (size--)
        *d++ = value;
}


static int16_t hda_clamp_s16(
    int32_t value)
{
    if (value > 32767)
        return 32767;

    if (value < -32768)
        return -32768;

    return (int16_t)value;
}


static int hda_clamp_volume(
    int volume)
{
    if (volume < 0)
        return 0;

    if (volume > 255)
        return 255;

    return volume;
}


static int hda_clamp_pan(
    int pan)
{
    if (pan < -255)
        return -255;

    if (pan > 255)
        return 255;

    return pan;
}


// Asset representation
typedef struct
{
    bool valid;

    char name[AUDIO_HDA_MAX_NAME_LENGTH];

    /*
     * Direct pointer into RAM_AUDIO_BASE.
     *
     * No allocation.
     * No decoding.
     * No copying.
     */
    const int16_t *samples;

    uint32_t frames;

} HDA_AUDIO_ASSET;


typedef struct
{
    bool active;

    HDA_AUDIO_ASSET *asset;

    uint32_t position;

    int volume;
    int pan;

    bool looping;

} HDA_AUDIO_VOICE;


// Backend state
static bool g_backend_initialized = false;

static int g_bus_volume[AUDIO_BUS_COUNT] =
{
    AUDIO_HDA_DEFAULT_VOLUME,
    AUDIO_HDA_DEFAULT_VOLUME
};


static HDA_AUDIO_ASSET
g_assets[AUDIO_HDA_MAX_ASSETS];


static HDA_AUDIO_VOICE
g_sfx_voices[AUDIO_HDA_MAX_SFX_VOICES];


static HDA_AUDIO_VOICE
g_music_voice;


static HDA_AUDIO_ASSET *hda_find_asset(
    const char *name)
{
    uint32_t i;

    if (!name)
        return 0;

    for (i = 0; i < AUDIO_HDA_MAX_ASSETS; ++i)
    {
        if (!g_assets[i].valid)
            continue;

        if (hda_str_equal(
            g_assets[i].name,
            name))
        {
            return &g_assets[i];
        }
    }

    return 0;
}

//BEGIN load the blob

#define AUDIO_BLOB_MAGIC_SIZE       8u
#define AUDIO_BLOB_NAME_SIZE        64u

#define AUDIO_BLOB_VERSION          1u

#define AUDIO_BLOB_HEADER_SIZE      20u
#define AUDIO_BLOB_ENTRY_SIZE       76u


typedef struct
{
    uint8_t magic[8];

    uint32_t version;
    uint32_t asset_count;
    uint32_t table_offset;

} HDA_AUDIO_BLOB_HEADER;


typedef struct
{
    uint8_t name[AUDIO_BLOB_NAME_SIZE];

    uint32_t offset;
    uint32_t size;
    uint32_t frames;

} HDA_AUDIO_BLOB_ENTRY;

static bool audio_hda_load_blob(
    const uint8_t *blob,
    uint32_t blob_size)
{
    uint32_t asset_count;
    uint32_t table_offset;
    uint32_t i;

    if (!blob)
    {
        kprintf("AUDIO BLOB: blob == NULL\n");
        return false;
    }

    if (blob_size < AUDIO_BLOB_HEADER_SIZE)
    {
        kprintf("AUDIO BLOB: too small: %u\n", blob_size);
        return false;
    }

    /*
     * Magic: "PZAUDIO\0"
     */
    if (!hda_fourcc(blob, 'P', 'Z', 'A', 'U'))
    {
        kprintf(
            "AUDIO BLOB: bad magic: "
            "%02X %02X %02X %02X %02X %02X %02X %02X\n",
            blob[0], blob[1], blob[2], blob[3],
            blob[4], blob[5], blob[6], blob[7]);

        return false;
    }

    if (blob[4] != 'D' ||
        blob[5] != 'I' ||
        blob[6] != 'O' ||
        blob[7] != '\0')
    {

        kprintf(
            "AUDIO BLOB: bad magic %02X %02X %02X %02X "
            "%02X %02X %02X %02X\n",
            blob[0], blob[1], blob[2], blob[3],
            blob[4], blob[5], blob[6], blob[7]);

        return false;
    }

    /*
     * Header:
     *
     *  +0   magic[8]
     *  +8   version
     *  +12  asset_count
     *  +16  table_offset
     */
    if (hda_rd32le(blob + 8u) != AUDIO_BLOB_VERSION)
    {
        kprintf(
            "AUDIO BLOB: bad version: %u\n",
            hda_rd32le(blob + 8u));

        return false;
    }

    asset_count = hda_rd32le(blob + 12u);

    table_offset = hda_rd32le(blob + 16u);

    if (asset_count == 0)
    {
        kprintf("AUDIO BLOB: zero assets\n");
        return false;
    }

    /*
     * Make sure the entire entry table fits.
     */
    if (asset_count > (0xFFFFFFFFu - table_offset) / AUDIO_BLOB_ENTRY_SIZE)
    {
        kprintf("AUDIO BLOB: table overflow\n");
        return false;
    }

    {
        uint32_t table_size =
            asset_count * AUDIO_BLOB_ENTRY_SIZE;

        if (table_offset > blob_size ||
            table_size > blob_size - table_offset)
        {
            kprintf(
                "AUDIO BLOB: table outside blob: "
                "offset=%u size=%u blob=%u\n",
                table_offset,
                table_size,
                blob_size);

            return false;
        }
    }

    /*
     * We have a fixed-size kernel asset array.
     */
    if (asset_count > AUDIO_HDA_MAX_ASSETS)
    {
        kprintf(
            "AUDIO BLOB: too many assets: %u\n",
            asset_count);

        return false;
    }

    /*
     * Clear the existing asset table.
     */
    hda_memset(
        g_assets,
        0,
        sizeof(g_assets));

    for (i = 0; i < asset_count; ++i)
    {
        uint32_t entry_offset;
        uint32_t data_offset;
        uint32_t data_size;
        uint32_t frames;

        uint32_t name_length;

        const uint8_t *entry;
        const uint8_t *data;

        HDA_AUDIO_ASSET *asset;

        entry_offset =
            table_offset +
            i * AUDIO_BLOB_ENTRY_SIZE;

        entry =
            blob + entry_offset;

        /*
         * Entry layout:
         *
         * +0   name[64]
         * +64  data offset
         * +68  data size
         * +72  frame count
         */
        data_offset =
            hda_rd32le(entry + 64u);

        data_size =
            hda_rd32le(entry + 68u);

        frames =
            hda_rd32le(entry + 72u);

        /*
         * Empty/invalid assets are rejected.
         */
        if (frames == 0)
        {
            kprintf(
                "AUDIO BLOB: asset %u has zero frames\n",
                i);
            return false;
        }

        if (data_size == 0)
        {
            kprintf(
                "AUDIO BLOB: asset %u has zero size\n",
                i);
            return false;
        }

        /*
         * Stereo S16LE:
         *
         * 4 bytes per frame.
         */

        if (frames > 0xFFFFFFFFu / 4u)
        {
            kprintf("AUDIO BLOB: frames > 0xFFFFFFFFu / 4u\n");
            return false;
        }

        if (data_size != frames * 4u)
        {
            kprintf(
                "AUDIO BLOB: asset %u size mismatch: "
                "size=%u frames=%u expected=%u\n",
                i,
                data_size,
                frames,
                frames * 4u);

            return false;
        }


        /*
         * Overflow-safe bounds check.
         */
        if (data_offset > blob_size)
            {
            kprintf("AUDIO BLOB: data_offset > blob_size\n");
            return false;
        }

        if (data_size > blob_size - data_offset)
            {
            kprintf("AUDIO BLOB: data_size > blob_size - data_offset\n");
            return false;
        }

        /*
         * PCM must be 16-bit aligned.
         */
        if (data_offset & 1u)
            {
            kprintf("AUDIO BLOB: data_offset & 1u\n");
            return false;
        }

        /*
         * Name must be NUL terminated inside the 64-byte field.
         */
        name_length = 0;

        while (name_length < AUDIO_BLOB_NAME_SIZE &&
               entry[name_length] != '\0')
        {
            ++name_length;
        }

        if (name_length == 0 || name_length >= AUDIO_HDA_MAX_NAME_LENGTH)
        {
            kprintf("AUDIO BLOB: name_length == 0 || name_length >= AUDIO_HDA_MAX_NAME_LENGTH\n");
            return false;
        }

        /*
         * Make sure there is no duplicate name.
         */
        if (hda_find_asset((const char *)entry))
        {
            kprintf("AUDIO BLOB: hda_find_asset()\n");
            return false;
        }

        asset = &g_assets[i];

        hda_memset(
            asset,
            0,
            sizeof(*asset));

        hda_memcpy(
            asset->name,
            entry,
            name_length);

        asset->name[name_length] = '\0';

        data = blob + data_offset;

        /*
         * IMPORTANT:
         *
         * No allocation.
         *
         * The asset directly references the packed PCM.
         */
        asset->samples = (const int16_t *)data;

        asset->frames = frames;

        asset->valid = true;
    }

    return true;
}

//END load the blob

// Voice handling
static void hda_voice_stop(
    HDA_AUDIO_VOICE *voice)
{
    if (!voice)
        return;

    voice->active = false;
    voice->asset = 0;
    voice->position = 0;
    voice->volume = 0;
    voice->pan = 0;
    voice->looping = false;
}


static HDA_AUDIO_VOICE *hda_find_free_sfx_voice(void)
{
    uint32_t i;

    for (i = 0; i < AUDIO_HDA_MAX_SFX_VOICES; ++i)
    {
        if (!g_sfx_voices[i].active)
            return &g_sfx_voices[i];
    }

    // All voices are busy. Replace voice 0. This keeps the policy deterministic.
    return &g_sfx_voices[0];
}


static void hda_voice_start(
    HDA_AUDIO_VOICE *voice,
    HDA_AUDIO_ASSET *asset,
    const AudioParams *params,
    bool looping)
{
    int volume;
    int pan;

    if (!voice || !asset)
        return;

    volume = AUDIO_HDA_DEFAULT_VOLUME;
    pan = 0;

    if (params)
    {
        volume = params->volume;
        pan = params->pan;
    }

    volume =
        hda_clamp_volume(volume);

    pan =
        hda_clamp_pan(pan);

    voice->asset = asset;
    voice->position = 0;

    voice->volume = volume;
    voice->pan = pan;

    voice->looping = looping;
    voice->active = true;
}

// Mixer
static void hda_mix_voice(
    HDA_AUDIO_VOICE *voice,
    int32_t *mix,
    uint32_t frames,
    int bus_volume)
{
    uint32_t frame;

    if (!voice ||
        !voice->active ||
        !voice->asset ||
        !voice->asset->valid ||
        !voice->asset->samples)
    {
        return;
    }

    if (bus_volume <= 0)
    {
        /*
         * Still advance the voice. Muting a bus should not pause audio.
         */
        bus_volume = 0;
    }

    for (frame = 0; frame < frames; ++frame)
    {
        HDA_AUDIO_ASSET *asset;
        uint32_t position;

        int32_t left;
        int32_t right;

        int left_gain;
        int right_gain;

        asset =
            voice->asset;

        position =
            voice->position;

        if (position >= asset->frames)
        {
            if (voice->looping)
            {
                position = 0;
                voice->position = 0;
            }
            else
            {
                voice->active = false;
                break;
            }
        }

        left =
            asset->samples[position * 2u + 0u];

        right =
            asset->samples[position * 2u + 1u];

        /*
         * Linear pan:
         *
         *      -255 = left
         *         0 = center
         *      +255 = right
         */
        if (voice->pan < 0)
        {
            left_gain = 255;
            right_gain =
                255 + voice->pan;
        }
        else
        {
            left_gain =
                255 - voice->pan;

            right_gain = 255;
        }

        /*
         * Voice volume.
         */
        left =
            (left * voice->volume) / 255;

        right =
            (right * voice->volume) / 255;

        /*
         * Pan.
         */
        left =
            (left * left_gain) / 255;

        right =
            (right * right_gain) / 255;

        /*
         * Bus volume.
         */
        left =
            (left * bus_volume) / 255;

        right =
            (right * bus_volume) / 255;

        mix[frame * 2u + 0u] += left;
        mix[frame * 2u + 1u] += right;

        ++voice->position;
    }
}


/*
 * HDA calls this whenever a half-buffer needs new PCM data.
 *
 * This callback is running synchronously from hda_pcm_service().
 * Do not perform filesystem operations here.
 *
 * All assets are already decoded into memory.
 */
static void audio_hda_pcm_fill(
    void *user_data,
    int16_t *samples,
    uint32_t frames)
{
    int32_t *mix;

    uint32_t i;

    (void)user_data;

    if (!samples)
        return;

    if (frames == 0)
        return;

    /*
     * frames * stereo * int32.
     *
     * Your current HDA half is only 1024 frames, so this is 8192 bytes.
     *
     * We allocate this on the stack.
     */
    {
        /*
         * C99 VLA.
         *
         * If your kernel intentionally avoids VLAs, replace this with
         * a fixed-size array sized to HDA_PCM_BUFFER_FRAMES.
         */
        int32_t mix_stack[HDA_PCM_BUFFER_FRAMES * 2u];

        mix = mix_stack;

        if (frames > HDA_PCM_BUFFER_FRAMES)
        {
            /*
             * Defensive fallback.
             */
            for (i = 0; i < frames * 2u; ++i)
                samples[i] = 0;

            return;
        }

        for (i = 0; i < frames * 2u; ++i)
            mix[i] = 0;

        /*
         * SFX.
         */
        for (i = 0; i < AUDIO_HDA_MAX_SFX_VOICES; ++i)
        {
            hda_mix_voice(
                &g_sfx_voices[i],
                mix,
                frames,
                g_bus_volume[AUDIO_BUS_SFX]);
        }

        /*
         * Music.
         */
        hda_mix_voice(
            &g_music_voice,
            mix,
            frames,
            g_bus_volume[AUDIO_BUS_MUSIC]);

        /*
         * Final clamp.
         */
        for (i = 0; i < frames * 2u; ++i)
        {
            samples[i] =
                hda_clamp_s16(
                    mix[i]);
        }
    }
}

// Backend initialization
bool audio_hda_init(void)
{
    uint32_t i;

    if (!hda_pcm_is_ready())
    {
        kprintf("HDA: pcm not ready\n");
        return false;
    }

    if (!g_audio_blob_loaded)
    {
        if (!audio_hda_load_blob(
                (const uint8_t *)RAM_AUDIO_BASE,
                AUDIO_BLOB_SIZE))
        {
            kprintf("HDA: audio blob LOAD FAILED\n");
            return false;
        }

        g_audio_blob_loaded = true;
    }

    hda_memset(
        g_sfx_voices,
        0,
        sizeof(g_sfx_voices));

    hda_memset(
        &g_music_voice,
        0,
        sizeof(g_music_voice));

    for (i = 0; i < AUDIO_BUS_COUNT; ++i)
        g_bus_volume[i] = AUDIO_HDA_DEFAULT_VOLUME;

    if (!hda_audio_switch_owner(
            HDA_AUDIO_OWNER_CHESS,
            audio_hda_pcm_fill,
            0))
    {
        kprintf("HDA: Chess ownership acquisition FAILED\n");
        return false;
    }

    g_backend_initialized = true;

    return true;
}

void audio_hda_shutdown(void)
{
    uint32_t i;

    if (!g_backend_initialized)
        return;

    hda_audio_release(HDA_AUDIO_OWNER_CHESS);

    for (i = 0; i < AUDIO_HDA_MAX_SFX_VOICES; ++i)
        hda_voice_stop(&g_sfx_voices[i]);

    hda_voice_stop(&g_music_voice);

    g_backend_initialized = false;
}

// non-destructive HDA lifecycle functions
bool audio_hda_activate(void)
{
    if (!g_backend_initialized)
        return false;

    return hda_audio_switch_owner(
        HDA_AUDIO_OWNER_CHESS,
        audio_hda_pcm_fill,
        0);
}

void audio_hda_deactivate(void)
{
    if (hda_audio_get_owner() == HDA_AUDIO_OWNER_CHESS)
        hda_audio_release(HDA_AUDIO_OWNER_CHESS);
}

// Preloading
bool audio_backend_preload_sound(const char *name)
{
    if (!g_backend_initialized)
        return false;

    return hda_find_asset(name) != 0;
}





bool audio_backend_preload_music(const char *name)
{
    if (!g_backend_initialized)
        return false;

    return hda_find_asset(name) != 0;
}

// SFX playback
void audio_hda_play_sound(
    const char *name,
    const AudioParams *params)
{
    HDA_AUDIO_ASSET *asset;
    HDA_AUDIO_VOICE *voice;

    if (!g_backend_initialized)
        return;

    asset =
        hda_find_asset(name);

    if (!asset)
        return;

    voice =
        hda_find_free_sfx_voice();

    /*
     * If this slot was previously occupied, replace it.
     */
    hda_voice_stop(voice);

    hda_voice_start(
        voice,
        asset,
        params,
        false);
}


void audio_backend_play_sound_looping(
    const char *name)
{
    HDA_AUDIO_ASSET *asset;
    HDA_AUDIO_VOICE *voice;

    if (!g_backend_initialized)
        return;

    asset =
        hda_find_asset(name);

    if (!asset)
        return;

    voice =
        hda_find_free_sfx_voice();

    hda_voice_stop(voice);

    hda_voice_start(
        voice,
        asset,
        0,
        true);
}


void audio_hda_stop_sound(
    const char *name)
{
    uint32_t i;

    if (!name)
        return;

    for (i = 0; i < AUDIO_HDA_MAX_SFX_VOICES; ++i)
    {
        HDA_AUDIO_VOICE *voice;

        voice =
            &g_sfx_voices[i];

        if (!voice->active)
            continue;

        if (!voice->asset)
            continue;

        if (hda_str_equal(
                voice->asset->name,
                name))
        {
            hda_voice_stop(voice);
        }
    }
}

// Music
void audio_backend_play_music(
    const char *name,
    AudioPlayMode mode)
{
    HDA_AUDIO_ASSET *asset;

    if (!g_backend_initialized)
        return;

    asset =
        hda_find_asset(name);

    if (!asset)
        return;

    hda_voice_stop(
        &g_music_voice);

    /*
     * Music uses the same AudioParams defaults:
     *
     * volume = 255
     * pan    = 0
     */
    g_music_voice.asset = asset;
    g_music_voice.position = 0;

    g_music_voice.volume = 255;
    g_music_voice.pan = 0;

    g_music_voice.looping =
        (mode == AUDIO_PLAY_LOOP);

    g_music_voice.active = true;
}


void audio_backend_stop_music(void)
{
    hda_voice_stop(
        &g_music_voice);
}

// Volume
void audio_backend_set_volume(
    AudioBus bus,
    int volume)
{
    if (bus < 0 ||
        bus >= AUDIO_BUS_COUNT)
    {
        return;
    }

    g_bus_volume[bus] =
        hda_clamp_volume(volume);
}
