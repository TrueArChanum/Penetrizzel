
// HD_audio.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef HD_AUDIO_H
#define HD_AUDIO_H

#include <stdint.h>
#include <stdbool.h>

#include "../DMA.h"
#include "../PCI.h"

#define HDA_CODEC_MAX_NODE                 0xFFu

#define HDA_CODEC_ROOT_NODE                0x00u

#define HDA_CODEC_MAX_FUNCTION_GROUPS      16u
#define HDA_CODEC_MAX_WIDGETS              256u
#define HDA_CODEC_MAX_CONNECTIONS          256u

#define HDA_CODEC_FUNCTION_GROUP_AUDIO     0x01u
#define HDA_CODEC_FUNCTION_GROUP_MODEM     0x02u

#define HDA_CODEC_WIDGET_AUDIO_OUTPUT      0x00u
#define HDA_CODEC_WIDGET_AUDIO_INPUT       0x01u
#define HDA_CODEC_WIDGET_AUDIO_MIXER       0x02u
#define HDA_CODEC_WIDGET_AUDIO_SELECTOR    0x03u
#define HDA_CODEC_WIDGET_PIN_COMPLEX       0x04u
#define HDA_CODEC_WIDGET_POWER             0x05u
#define HDA_CODEC_WIDGET_VOLUME_KNOB       0x06u
#define HDA_CODEC_WIDGET_BEEP              0x07u
#define HDA_CODEC_WIDGET_VENDOR            0x0Fu

#define HDA_CODEC_VERB_GET_CONNECTION_SELECT       0xF01u
#define HDA_CODEC_VERB_GET_PIN_WIDGET_CONTROL      0xF07u
#define HDA_CODEC_VERB_GET_PIN_SENSE               0xF09u
#define HDA_CODEC_VERB_GET_PIN_CONFIGURATION       0xF1Cu

#define HDA_CODEC_VERB_SET_CONNECTION_SELECT       0x701u
#define HDA_CODEC_VERB_SET_POWER_STATE             0x705u
#define HDA_CODEC_VERB_SET_STREAM_CHANNEL          0x706u
#define HDA_CODEC_VERB_SET_PIN_WIDGET_CONTROL      0x707u
#define HDA_CODEC_VERB_SET_EAPD                    0x70Cu
#define HDA_CODEC_VERB_SET_STREAM_FORMAT            0x200u
#define HDA_CODEC_VERB_SET_AMPLIFIER_GAIN           0x300u

#define HDA_CODEC_PINCAP_IMPEDANCE_SENSE           (1u << 0)
#define HDA_CODEC_PINCAP_TRIGGER_REQUIRED          (1u << 1)
#define HDA_CODEC_PINCAP_PRESENCE_DETECT           (1u << 2)
#define HDA_CODEC_PINCAP_HEADPHONE_DRIVE           (1u << 3)
#define HDA_CODEC_PINCAP_OUTPUT                    (1u << 4)
#define HDA_CODEC_PINCAP_INPUT                     (1u << 5)
#define HDA_CODEC_PINCAP_BALANCED                  (1u << 6)
#define HDA_CODEC_PINCAP_HDMI                     (1u << 7)
#define HDA_CODEC_PINCAP_EAPD                     (1u << 16)
#define HDA_CODEC_PINCAP_DP                       (1u << 24)

#define HDA_CODEC_PIN_DEFAULT_DEVICE_MASK          0x00F00000u
#define HDA_CODEC_PIN_DEFAULT_DEVICE_SHIFT         20u

#define HDA_CODEC_PIN_DEFAULT_LOCATION_MASK        0x3F000000u
#define HDA_CODEC_PIN_DEFAULT_LOCATION_SHIFT       24u

#define HDA_CODEC_PIN_DEFAULT_CONNECTIVITY_MASK    0xC0000000u
#define HDA_CODEC_PIN_DEFAULT_CONNECTIVITY_SHIFT   30u

#define HDA_CODEC_PIN_DEFAULT_ASSOCIATION_MASK     0x000000F0u
#define HDA_CODEC_PIN_DEFAULT_ASSOCIATION_SHIFT    4u

#define HDA_CODEC_PIN_DEFAULT_SEQUENCE_MASK        0x0000000Fu
#define HDA_CODEC_PIN_DEFAULT_SEQUENCE_SHIFT       0u

#define HDA_CODEC_PIN_DEVICE_LINE_OUT              0x0u
#define HDA_CODEC_PIN_DEVICE_SPEAKER               0x1u
#define HDA_CODEC_PIN_DEVICE_HEADPHONE             0x2u
#define HDA_CODEC_PIN_DEVICE_SPDIF_OUT             0x4u
#define HDA_CODEC_PIN_DEVICE_DIGITAL_OTHER_OUT     0x5u

#define HDA_CODEC_PIN_CONNECTIVITY_JACK            0u
#define HDA_CODEC_PIN_CONNECTIVITY_NONE            1u
#define HDA_CODEC_PIN_CONNECTIVITY_FIXED           2u
#define HDA_CODEC_PIN_CONNECTIVITY_BOTH            3u

#define HDA_CODEC_PIN_CONTROL_OUT_ENABLE           (1u << 6)
#define HDA_CODEC_PIN_CONTROL_HP_ENABLE            (1u << 7)
#define HDA_CODEC_PIN_CONTROL_IN_ENABLE            (1u << 5)

#define HDA_CODEC_PIN_SENSE_PRESENCE               (1u << 31)

#define HDA_CODEC_MAX_PLAYBACK_PATH_NODES          32u
#define HDA_CODEC_MAX_PLAYBACK_PINS                32u


#define HDA_CODEC_VERB_GET_PARAMETER       0xF00u
#define HDA_CODEC_VERB_GET_CONNECTION_LIST 0xF02u

#define HDA_CODEC_PARAM_VENDOR_ID          0x00u
#define HDA_CODEC_PARAM_SUBSYSTEM_ID       0x01u
#define HDA_CODEC_PARAM_REVISION_ID        0x02u
#define HDA_CODEC_PARAM_NODE_COUNT         0x04u
#define HDA_CODEC_PARAM_FUNCTION_GROUP     0x05u
#define HDA_CODEC_PARAM_AUDIO_GROUP_CAPS   0x08u
#define HDA_CODEC_PARAM_WIDGET_CAPS        0x09u
#define HDA_CODEC_PARAM_PCM_RATES          0x0Au
#define HDA_CODEC_PARAM_FORMATS            0x0Bu
#define HDA_CODEC_PARAM_PIN_CAPS           0x0Cu
#define HDA_CODEC_PARAM_INPUT_AMP_CAPS     0x0Du
#define HDA_CODEC_PARAM_CONNECTION_LIST    0x0Eu
#define HDA_CODEC_PARAM_POWER_STATES       0x0Fu
#define HDA_CODEC_PARAM_PROCESSING_CAPS    0x10u
#define HDA_CODEC_PARAM_GPIO_COUNT         0x11u
#define HDA_CODEC_PARAM_OUTPUT_AMP_CAPS    0x12u
#define HDA_CODEC_PARAM_VOLUME_CAPS        0x13u

#define HDA_CODEC_FG_TYPE_MASK             0x000000FFu
#define HDA_CODEC_FG_UNSOLICITED          (1u << 8)

#define HDA_CODEC_WCAP_STEREO             (1u << 0)
#define HDA_CODEC_WCAP_INPUT_AMP          (1u << 1)
#define HDA_CODEC_WCAP_OUTPUT_AMP         (1u << 2)
#define HDA_CODEC_WCAP_AMP_OVERRIDE       (1u << 3)
#define HDA_CODEC_WCAP_FORMAT_OVERRIDE    (1u << 4)
#define HDA_CODEC_WCAP_STRIPE             (1u << 5)
#define HDA_CODEC_WCAP_PROCESSING         (1u << 6)
#define HDA_CODEC_WCAP_UNSOLICITED        (1u << 7)
#define HDA_CODEC_WCAP_CONNECTION_LIST    (1u << 8)
#define HDA_CODEC_WCAP_DIGITAL            (1u << 9)
#define HDA_CODEC_WCAP_POWER              (1u << 10)
#define HDA_CODEC_WCAP_LR_SWAP            (1u << 11)
#define HDA_CODEC_WCAP_CONTENT_PROTECTION (1u << 12)

#define HDA_CODEC_WCAP_CHANNEL_EXT_SHIFT   13u
#define HDA_CODEC_WCAP_CHANNEL_EXT_MASK    0x0000E000u

#define HDA_CODEC_WCAP_DELAY_SHIFT         16u
#define HDA_CODEC_WCAP_DELAY_MASK          0x000F0000u

#define HDA_CODEC_WCAP_TYPE_SHIFT          20u
#define HDA_CODEC_WCAP_TYPE_MASK           0x00F00000u

#define HDA_CODEC_CONNECTION_LONG          0x80u
#define HDA_CODEC_CONNECTION_LENGTH_MASK   0x7Fu

#define HDA_CODEC_CONNECTION_RANGE_SHORT   0x80u
#define HDA_CODEC_CONNECTION_RANGE_LONG    0x8000u

#define HDA_CODEC_CONNECTION_SHORT_MASK    0x7Fu
#define HDA_CODEC_CONNECTION_LONG_MASK     0x7FFFu


#define HDA_PCI_CLASS                      0x04u
#define HDA_PCI_SUBCLASS                   0x03u

#define HDA_CODEC_COUNT                    15u
#define HDA_CODEC_MASK                     0x7FFFu
#define HDA_CODEC_MAX_ADDRESS              0x0Fu

#define HDA_CODEC_MAX_VERB                 0x0FFFu
#define HDA_CODEC_MAX_PAYLOAD              0xFFu

#define HDA_CODEC_PARAM_REVISION_ID        0x02u
#define HDA_CODEC_PARAM_FUNCTION_GROUP     0x05u
#define HDA_CODEC_PARAM_AUDIO_GROUP_CAPS   0x08u
#define HDA_CODEC_PARAM_WIDGET_CAPS        0x09u
#define HDA_CODEC_PARAM_PCM_RATES          0x0Au
#define HDA_CODEC_PARAM_FORMATS            0x0Bu
#define HDA_CODEC_PARAM_PIN_CAPS           0x0Cu
#define HDA_CODEC_PARAM_INPUT_AMP_CAPS     0x0Du
#define HDA_CODEC_PARAM_CONNECTION_LIST    0x0Eu
#define HDA_CODEC_PARAM_POWER_STATES       0x0Fu
#define HDA_CODEC_PARAM_PROCESSING_CAPS    0x10u
#define HDA_CODEC_PARAM_GPIO_COUNT         0x11u
#define HDA_CODEC_PARAM_OUTPUT_AMP_CAPS    0x12u
#define HDA_CODEC_PARAM_VOLUME_CAPS        0x13u


#define HDA_CODEC_AMPCAP_OFFSET_MASK        0x0000007Fu
#define HDA_CODEC_AMPCAP_OFFSET_SHIFT       0u

#define HDA_CODEC_AMPCAP_NUM_STEPS_MASK     0x00007F00u
#define HDA_CODEC_AMPCAP_NUM_STEPS_SHIFT    8u

#define HDA_CODEC_AMPCAP_STEP_SIZE_MASK     0x007F0000u
#define HDA_CODEC_AMPCAP_STEP_SIZE_SHIFT    16u

#define HDA_CODEC_AMPCAP_MUTE               (1u << 31)

#define HDA_CODEC_AMP_PAYLOAD_OUTPUT        (1u << 15)
#define HDA_CODEC_AMP_PAYLOAD_INPUT         (1u << 14)
#define HDA_CODEC_AMP_PAYLOAD_LEFT          (1u << 13)
#define HDA_CODEC_AMP_PAYLOAD_RIGHT         (1u << 12)

#define HDA_CODEC_AMP_PAYLOAD_INDEX_SHIFT   8u
#define HDA_CODEC_AMP_PAYLOAD_INDEX_MASK    0x0F00u

#define HDA_CODEC_AMP_PAYLOAD_MUTE          (1u << 7)
#define HDA_CODEC_AMP_PAYLOAD_GAIN_MASK     0x007Fu

#define HDA_CODEC_EAPD_ENABLE               (1u << 1)
#define HDA_CODEC_EAPD_BTL                  (1u << 0)
#define HDA_CODEC_EAPD_LR_SWAP              (1u << 2)


#define HDA_TARGET_CODEC_VENDOR_REALTEK       0x10ECu
#define HDA_TARGET_CODEC_DEVICE_ALC1220       0x1220u

#define HDA_TARGET_CODEC_ID_REALTEK_ALC1220   0x10EC1220u

#define HDA_PCM_SAMPLE_RATE_48000        48000u
#define HDA_PCM_CHANNELS_STEREO          2u
#define HDA_PCM_BITS_PER_SAMPLE_16       16u

#define HDA_PCM_BDL_ENTRIES              2u
#define HDA_PCM_BUFFER_FRAMES         2048u    // 60-Hz polled


#define HDA_PCM_BYTES_PER_SAMPLE         2u
#define HDA_PCM_FRAME_BYTES              4u

#define HDA_PCM_BUFFER_SIZE (HDA_PCM_BUFFER_FRAMES * HDA_PCM_FRAME_BYTES)

#define HDA_PCM_BDL_ALIGNMENT            128u
#define HDA_PCM_BUFFER_ALIGNMENT         128u

#define HDA_PCM_STREAM_TAG               1u
#define HDA_PCM_STREAM_CHANNEL           0u

#define HDA_PCM_FORMAT_48K_16_STEREO     0x0011u


typedef struct
{
    uint32_t address_low;
    uint32_t address_high;
    uint32_t length;
    uint32_t flags;
} HDA_BDL_ENTRY;


// NOTE: gives the HDA layer ownership of the DMA ring while allowing the eventual Clown mixer to provide samples
typedef void (*HDA_PCM_FILL_CALLBACK)(
    void *user_data,
    int16_t *samples,
    uint32_t frames
);

// Ownership stuff
typedef enum
{
    HDA_AUDIO_OWNER_NONE = 0,
    HDA_AUDIO_OWNER_WURM,
    HDA_AUDIO_OWNER_CLOWN,
    HDA_AUDIO_OWNER_CHESS,
    HDA_AUDIO_OWNER_PNO

} HDA_AUDIO_OWNER;

HDA_AUDIO_OWNER hda_audio_get_owner(void);
bool hda_audio_acquire(HDA_AUDIO_OWNER owner);
void hda_audio_release(HDA_AUDIO_OWNER owner);
bool hda_audio_switch_owner(
    HDA_AUDIO_OWNER owner,
    HDA_PCM_FILL_CALLBACK callback,
    void *user_data);


typedef struct
{
    bool valid;
    bool running;

    uint8_t stream_index;
    uint8_t stream_tag;
    uint8_t stream_channel;

    uint8_t codec_address;

    uint8_t pin_node;
    uint8_t converter_node;

    uint16_t format;

    uint32_t sample_rate;
    uint8_t channels;
    uint8_t bits_per_sample;

    uint32_t frame_bytes;
    uint32_t buffer_frames;
    uint32_t buffer_size;

    uint32_t half_frames;
    uint32_t half_size;

    DMA_BUFFER bdl;
    DMA_BUFFER buffer;

    uint32_t stream_base;

    HDA_PCM_FILL_CALLBACK fill_callback;
    void *fill_user_data;

    uint8_t refill_half;
    uint32_t last_position;
    uint32_t underrun_count;

} HDA_PCM_STREAM;


typedef struct
{
    bool valid;

    uint8_t node;

    uint32_t default_config;
    uint32_t pin_caps;

    uint8_t default_device;
    uint8_t default_location;
    uint8_t default_connectivity;
    uint8_t association;
    uint8_t sequence;

    bool output_capable;
    bool input_capable;
    bool headphone_capable;
    bool presence_detect_capable;
    bool digital;

    uint32_t pin_control;
    bool pin_control_valid;

    uint32_t pin_sense;
    bool pin_sense_valid;

} HDA_CODEC_PIN;


typedef struct
{
    bool valid;

    uint8_t pin_node;
    uint8_t converter_node;

    uint16_t node_count;
    uint8_t nodes[HDA_CODEC_MAX_PLAYBACK_PATH_NODES];

} HDA_CODEC_PLAYBACK_PATH;


typedef struct
{
    uint8_t node;
    uint32_t value;
} HDA_CODEC_CONNECTION;


typedef struct
{
    uint8_t node;

    uint32_t widget_caps;

    uint8_t widget_type;

    uint32_t pcm_rates;
    uint32_t stream_formats;
    uint32_t pin_caps;

    uint32_t input_amp_caps;
    uint32_t output_amp_caps;
    uint32_t power_states;
    uint32_t processing_caps;

    //TODO? But GPIO information isn't a normal widget parameter. The HDA parameter 0x11 is the GPIO count/capability
    //      information associated with the function group, not an individual widget. The standard parameter list separates GPIO information from widget parameters.
    uint32_t gpio_caps;

    uint32_t volume_caps;

    uint32_t connection_parameter;

    uint16_t connection_count;
    HDA_CODEC_CONNECTION connections[HDA_CODEC_MAX_CONNECTIONS];

    bool has_pcm_rates;
    bool has_stream_formats;
    bool has_pin_caps;
    bool has_input_amp_caps;
    bool has_output_amp_caps;
    bool has_power_states;
    bool has_processing_caps;
    bool has_gpio_caps; // TODO
    bool has_volume_caps;
    bool has_connections;
} HDA_CODEC_WIDGET;

typedef struct
{
    uint8_t node;

    uint8_t type;

    uint32_t capabilities;

    uint16_t start_node;
    uint16_t node_count;
} HDA_CODEC_FUNCTION_GROUP;


typedef struct
{
    bool valid;

    uint8_t codec_address;

    uint32_t vendor_id;
    uint32_t subsystem_id;
    uint32_t revision_id;

    uint16_t root_start_node;
    uint16_t root_node_count;

    uint8_t function_group_count;

    HDA_CODEC_FUNCTION_GROUP
    function_groups[HDA_CODEC_MAX_FUNCTION_GROUPS];

    uint8_t audio_function_group_index;

    uint16_t widget_count;

    HDA_CODEC_WIDGET
    widgets[HDA_CODEC_MAX_WIDGETS];

    uint16_t pin_count;

    HDA_CODEC_PIN
    pins[HDA_CODEC_MAX_PLAYBACK_PINS];

    HDA_CODEC_PLAYBACK_PATH
    playback_path;

} HDA_CODEC_TOPOLOGY;


typedef struct
{
    bool valid;

    uint8_t codec_address;

    uint32_t vendor_id;
    uint16_t vendor;
    uint16_t device;

    uint32_t subsystem_id;
    uint32_t revision_id;

    const PCI_DEVICE *controller;

    const HDA_CODEC_TOPOLOGY *topology;
} HDA_TARGET_CODEC;


bool hda_send_verb(
    uint8_t codec,
    uint8_t node,
    uint16_t verb,
    uint16_t payload,
    uint32_t *response);

bool hda_codec_get_parameter(
    uint8_t codec,
    uint8_t node,
    uint8_t parameter,
    uint32_t *response);

bool hda_init(
    const PCI_DEVICE *pci,
    PCI_MMIO_MAP map,
    PCI_MMIO_UNMAP unmap
);

void hda_shutdown(void);

bool hda_is_available(void);

void hda_set_enabled(bool enabled);

bool hda_codec_enumerate(
    uint8_t codec,
    HDA_CODEC_TOPOLOGY *topology
);

const HDA_CODEC_TOPOLOGY *hda_codec_get_topology(void);

const HDA_CODEC_WIDGET *hda_codec_find_widget(
    uint8_t node
);

const HDA_CODEC_WIDGET *hda_codec_find_widget_type(
    uint8_t widget_type
);

bool hda_codec_is_target(
    uint32_t vendor_id
);

bool hda_find_target_controller(
    const PCI_DEVICE **controller,
    uint8_t *codec_address
);

bool hda_init_target(
    PCI_MMIO_MAP map,
    PCI_MMIO_UNMAP unmap
);

const PCI_DEVICE *hda_get_controller(void);

uint8_t hda_get_codec_address(void);

bool hda_get_target_codec(
    HDA_TARGET_CODEC *codec
);

uint16_t hda_codec_get_pin_count(void);

const HDA_CODEC_PIN *hda_codec_get_pin(
    uint16_t index
);

const HDA_CODEC_PIN *hda_codec_find_pin(
    uint8_t node
);

const HDA_CODEC_PIN *hda_codec_find_playback_pin(void);

bool hda_codec_find_playback_path(
    uint8_t pin_node,
    HDA_CODEC_PLAYBACK_PATH *path
);

const HDA_CODEC_PLAYBACK_PATH *hda_codec_get_playback_path(void);

bool hda_codec_discover_playback_path(void);

bool hda_pcm_setup(void);

bool hda_pcm_start(void);

bool hda_pcm_stop(void);

bool hda_pcm_is_ready(void);

bool hda_pcm_is_running(void);

void *hda_pcm_get_buffer(void);

uint32_t hda_pcm_get_buffer_size(void);

uint32_t hda_pcm_get_buffer_frames(void);

uint32_t hda_pcm_get_frame_bytes(void);

uint32_t hda_pcm_get_position(void);

const HDA_PCM_STREAM *hda_pcm_get_stream(void);

bool hda_pcm_set_fill_callback( // is the future Clown mixer interface.
    HDA_PCM_FILL_CALLBACK callback,
    void *user_data
);

bool hda_pcm_service(void); // is the temporary (means: foreva...) polling replacement for interrupts. TODO

bool hda_pcm_fill(  // is useful for directly testing the DMA path.
    const int16_t *samples,
    uint32_t frames
);

uint32_t hda_pcm_get_underruns(void);

uint32_t hda_pcm_get_position_frames(void);


bool hda_init_target_pcm(
    PCI_MMIO_MAP map,
    PCI_MMIO_UNMAP unmap);


#endif
