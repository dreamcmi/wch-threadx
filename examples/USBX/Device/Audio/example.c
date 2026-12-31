/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief USBX Audio 1.0（UAC 1.0）音频流设备示例：麦克风上行 PCM 帧写入与静音/音量控制。
 * @details 使用 Eclipse ThreadX USBX 官方 Audio 1.0 设备类 API：
 *          - AC 接口 0（Input Terminal + Feature Unit + Output Terminal）+ AS 接口 1（Alt 0/1）；
 *          - 通过 ux_device_class_audio10_control_process() 处理静音、音量和采样率控制请求；
 *          - 主机切换至 Alt 1 后，按 16 kHz / 16-bit 单声道 PCM（每毫秒 32 字节）写入 1 kHz
 *            正弦测试音。全速每帧发送一次，高速每 8 个微帧发送一次。
 */
#include "ux_example_common.h"
#include "ux_device_class_audio.h"
#include "ux_device_class_audio10.h"

#define TAG "UX_AUDIO10"

enum
{
    AUDIO_EP_ISO_IN = 0x81u,
    AUDIO_SAMPLE_RATE = 16000u,
    AUDIO_INTERVAL_FS = 1u,
    AUDIO_INTERVAL_HS = 4u,
    AUDIO_PACKETS_PER_SEC = 1000u >> (AUDIO_INTERVAL_FS - 1u),
    AUDIO_FRAME_BYTES = AUDIO_SAMPLE_RATE * 2u / AUDIO_PACKETS_PER_SEC,
    AUDIO_ISO_MPS = 64u,
    AUDIO_AC_CS_TOTAL_LEN = 39u,
    AUDIO_CONFIG_TOTAL_LEN = 117u,
    AUDIO_TERMINAL_IN_ID = 1u,
    AUDIO_FEATURE_UNIT_ID = 2u,
    AUDIO_TERMINAL_OUT_ID = 3u,
    AUDIO_STREAM_FRAME_NB = 4u,
#ifdef WCH_USBX_H417
    AUDIO_POOL_SIZE = 16384u,
    AUDIO_STREAM_STACK = 2048u,
#elif WCH_RAM_KB <= 12
    AUDIO_POOL_SIZE = 3456u,
    AUDIO_STREAM_STACK = 1024u,
#else
    AUDIO_POOL_SIZE = WCH_RAM_KB <= 20 ? 6144u : 7168u,
    AUDIO_STREAM_STACK = 1024u,
#endif
};

_Static_assert((8000u >> (AUDIO_INTERVAL_HS - 1u)) == AUDIO_PACKETS_PER_SEC,
               "Audio FS and HS service intervals must match");
_Static_assert(AUDIO_FRAME_BYTES <= AUDIO_ISO_MPS &&
                   AUDIO_ISO_MPS <= UX_SLAVE_REQUEST_DATA_MAX_LENGTH,
               "Audio packet exceeds endpoint or USBX buffer");

/* UAC 1.0 离散采样频率子表（格式与 Format Type I 描述符末尾一致，供 audio10_control_process
 * 使用）。 */
static UCHAR g_audio_sam_freq_types[] = {
    1u,
    UX_EX_LE24(AUDIO_SAMPLE_RATE),
};

/* clang-format off */
#define AUDIO_CONFIG_DESC(iso_interval)                                                            \
    /* 配置描述符 (9 B) */                                                                         \
    UX_EX_CONFIG_DESC(AUDIO_CONFIG_TOTAL_LEN, 2u, 1u, 0u, 0x80u, 50u),                             \
    /* IAD 绑定 AC 接口 0 与 AS 接口 1 到同一个 Audio 类实例 (8 B) */                               \
    UX_EX_IAD_DESC(0u, 2u, UX_DEVICE_CLASS_AUDIO_CLASS, UX_DEVICE_CLASS_AUDIO_SUBCLASS_CONTROL,    \
                   0x00u, 0u),                                                                     \
    /* 接口 0: Audio Control (9 B) */                                                              \
    UX_EX_INTERFACE_DESC(0u, 0u, 0u, UX_DEVICE_CLASS_AUDIO_CLASS,                                  \
                         UX_DEVICE_CLASS_AUDIO_SUBCLASS_CONTROL, 0x00u, 0u),                       \
    /* CS AC Header (9 B) */                                                                       \
    9u, UX_DEVICE_CLASS_AUDIO_CS_INTERFACE, UX_DEVICE_CLASS_AUDIO10_AC_HEADER,                     \
        UX_EX_LE16(0x0100u), UX_EX_LE16(AUDIO_AC_CS_TOTAL_LEN), 1u, 1u,                            \
    /* CS AC Input Terminal: Microphone (12 B) */                                                  \
    12u, UX_DEVICE_CLASS_AUDIO_CS_INTERFACE, UX_DEVICE_CLASS_AUDIO10_AC_INPUT_TERMINAL,            \
        AUDIO_TERMINAL_IN_ID, UX_EX_LE16(UX_DEVICE_CLASS_AUDIO_MICROPHONE), 0u, 1u,                \
        UX_EX_LE16(0x0001u), 0u, 0u,                                                               \
    /* CS AC Feature Unit: Master Mute + Volume (9 B) */                                           \
    9u, UX_DEVICE_CLASS_AUDIO_CS_INTERFACE, UX_DEVICE_CLASS_AUDIO10_AC_FEATURE_UNIT,               \
        AUDIO_FEATURE_UNIT_ID, AUDIO_TERMINAL_IN_ID, 1u, 0x03u, 0x00u, 0u,                         \
    /* CS AC Output Terminal: USB Streaming (9 B) */                                               \
    9u, UX_DEVICE_CLASS_AUDIO_CS_INTERFACE, UX_DEVICE_CLASS_AUDIO10_AC_OUTPUT_TERMINAL,            \
        AUDIO_TERMINAL_OUT_ID, UX_EX_LE16(UX_DEVICE_CLASS_AUDIO_USB_STREAMING), 0u,                \
        AUDIO_FEATURE_UNIT_ID, 0u,                                                                 \
    /* 接口 1 Alt 0: Audio Streaming 零带宽空闲态 (9 B) */                                          \
    UX_EX_INTERFACE_DESC(1u, 0u, 0u, UX_DEVICE_CLASS_AUDIO_CLASS,                                  \
                         UX_DEVICE_CLASS_AUDIO_SUBCLASS_AUDIOSTREAMING, 0x00u, 0u),                \
    /* 接口 1 Alt 1: Audio Streaming 活动态 (9 B) */                                                \
    UX_EX_INTERFACE_DESC(1u, 1u, 1u, UX_DEVICE_CLASS_AUDIO_CLASS,                                  \
                         UX_DEVICE_CLASS_AUDIO_SUBCLASS_AUDIOSTREAMING, 0x00u, 0u),                \
    /* CS AS General: 16-bit PCM (7 B) */                                                          \
    7u, UX_DEVICE_CLASS_AUDIO_CS_INTERFACE, UX_DEVICE_CLASS_AUDIO10_AS_GENERAL,                    \
        AUDIO_TERMINAL_OUT_ID, 1u, UX_EX_LE16(UX_DEVICE_CLASS_AUDIO10_FORMAT_PCM),                 \
    /* CS AS Format Type I: 16 kHz / 16-bit / Mono (11 B) */                                       \
    11u, UX_DEVICE_CLASS_AUDIO_CS_INTERFACE, UX_DEVICE_CLASS_AUDIO10_AS_FORMAT_TYPE,               \
        UX_DEVICE_CLASS_AUDIO_FORMAT_TYPE_I, 1u, 2u, 16u, 1u, UX_EX_LE24(AUDIO_SAMPLE_RATE),       \
    /* UAC 1.0 标准等时音频数据端点描述符 (9 B) */                                                  \
    9u, UX_ENDPOINT_DESCRIPTOR_ITEM, AUDIO_EP_ISO_IN,                                              \
        (UX_DEVICE_CLASS_AUDIO_EP_TRANSFER_TYPE_ISOCHRONOUS |                                      \
         UX_DEVICE_CLASS_AUDIO_EP_SYNCHRONIZATION_TYPE_ASYNCHRONOUS),                              \
        UX_EX_LE16(AUDIO_ISO_MPS), (iso_interval), 0u, 0u,                                         \
    /* CS AS 音频数据端点描述符 (7 B) */                                                            \
    7u, UX_DEVICE_CLASS_AUDIO_CS_ENDPOINT, UX_DEVICE_CLASS_AUDIO10_EP_GENERAL,                     \
        0x01u, 0x00u, UX_EX_LE16(0x0000u)

#ifdef WCH_USBX_FS
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE30u, 0x0100u, 1u, 2u, 3u, 1u),
    AUDIO_CONFIG_DESC(AUDIO_INTERVAL_FS),
};
_Static_assert(sizeof(g_fs_framework) == 18u + AUDIO_CONFIG_TOTAL_LEN, "FS audio descriptor size");
#else
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE30u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0xEFu, 0x02u, 0x01u, 1u),
    AUDIO_CONFIG_DESC(AUDIO_INTERVAL_FS),
};

static UCHAR g_hs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE30u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0xEFu, 0x02u, 0x01u, 1u),
    AUDIO_CONFIG_DESC(AUDIO_INTERVAL_HS),
};
_Static_assert(sizeof(g_hs_framework) == 18u + 10u + AUDIO_CONFIG_TOTAL_LEN,
               "HS audio descriptor size");
#endif

static UCHAR g_string_framework[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x12" "WCH USBX Audio 1.0"
    "\x09\x04\x03\x0a" "WCHAUD0100";
/* clang-format on */

/* 16 点 1 kHz 正弦波查找表（16 kHz 采样率下每 16 个样本正好 1 ms / 1 周期）。 */
static const int16_t g_sine_1khz[16] = {
    0, 3061, 5656, 7391, 8000, 7391, 5656, 3061, 0, -3061, -5656, -7391, -8000, -7391, -5656, -3061,
};
_Static_assert(sizeof(g_sine_1khz) == AUDIO_FRAME_BYTES,
               "Audio packet must contain one sine period");

static UX_EX_POOL_ATTR UCHAR g_ux_pool[AUDIO_POOL_SIZE];
static UX_DEVICE_CLASS_AUDIO_STREAM *volatile g_audio_stream;
static TX_SEMAPHORE g_audio_wake;
static volatile UINT g_start_pending;
static volatile ULONG g_frames_done;
static volatile ULONG g_empty_frames;

static UX_DEVICE_CLASS_AUDIO10_CONTROL g_audio_control;
static UX_DEVICE_CLASS_AUDIO10_CONTROL_GROUP g_audio_control_group;

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[UX_EX_STACK_SMALL];

static void audio_instance_activate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    ux_example_state_notify(UX_DEVICE_CONFIGURED);
    EXAMPLE_LOG_INFO(TAG, "Audio 1.0 activated");
}

static void audio_instance_deactivate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    g_audio_stream = UX_NULL;
    g_start_pending = UX_FALSE;
    EXAMPLE_LOG_INFO(TAG, "Audio 1.0 deactivated");
}

/** @brief 响应主机 UAC 1.0 类控制请求（静音、音量、采样频率）。 */
static UINT audio_control_process(UX_DEVICE_CLASS_AUDIO *audio, UX_SLAVE_TRANSFER *transfer)
{
    UINT status = ux_device_class_audio10_control_process(audio, transfer, &g_audio_control_group);
    if (status == UX_SUCCESS && g_audio_control.ux_device_class_audio10_control_changed != 0u)
    {
        EXAMPLE_LOG_INFO(TAG, "UAC1.0 control changed=0x%lx mute=%u vol=%d freq=%lu",
                         g_audio_control.ux_device_class_audio10_control_changed,
                         (UINT)g_audio_control.ux_device_class_audio10_control_mute[0],
                         (int)g_audio_control.ux_device_class_audio10_control_volume[0],
                         g_audio_control.ux_device_class_audio10_control_sam_freq);
    }
    return status;
}

/** @brief 主机切换音频流接口备用设置（Alt 0 停止 / Alt 1 启动等时流）时的回调。 */
static void audio_stream_change(UX_DEVICE_CLASS_AUDIO_STREAM *stream, ULONG alternate_setting)
{
    g_audio_stream = alternate_setting == 1u ? stream : UX_NULL;
    g_start_pending = alternate_setting == 1u;
    tx_semaphore_put(&g_audio_wake);
    EXAMPLE_LOG_INFO(TAG, "Audio stream alternate setting -> %lu", alternate_setting);
}

/** @brief 单帧音频等时发送完成回调。 */
static void audio_stream_frame_done(UX_DEVICE_CLASS_AUDIO_STREAM *stream, ULONG length)
{
    if (stream == g_audio_stream)
    {
        if (length == AUDIO_FRAME_BYTES)
            ++g_frames_done;
        else
            ++g_empty_frames;
        tx_semaphore_put(&g_audio_wake);
    }
}

/** @brief 按主声道静音和音量生成 1 ms PCM。USBX 在返回前将其复制到帧队列。 */
static UINT audio_write_frame(UX_DEVICE_CLASS_AUDIO_STREAM *stream)
{
    /* 每 1 dB 一档，线性增益为 round(32768 * 10^(-dB/20))。 */
    static const uint16_t gains[] = {32768, 29205, 26029, 23198, 20675, 18427, 16423, 14637, 13045,
                                     11627, 10362, 9235,  8231,  7336,  6538,  5827,  5193};
    int volume = g_audio_control.ux_device_class_audio10_control_volume[0];
    int db = volume >= 0 ? 0 : (volume <= -4096 ? 16 : (-volume + 128) / 256);
    int gain = g_audio_control.ux_device_class_audio10_control_mute[0] ? 0 : gains[db];
    int16_t pcm[EXAMPLE_ARRAY_SIZE(g_sine_1khz)];
    for (UINT i = 0; i < EXAMPLE_ARRAY_SIZE(pcm); ++i)
        pcm[i] = (int16_t)((g_sine_1khz[i] * gain) / 32768);
    return ux_device_class_audio_frame_write(stream, (UCHAR *)pcm, sizeof(pcm));
}

static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(tx_semaphore_create(&g_audio_wake, "audio_wake", 0u));
    memset(&g_audio_control, 0, sizeof(g_audio_control));
    g_audio_control.ux_device_class_audio10_control_ep_addr = AUDIO_EP_ISO_IN;
    g_audio_control.ux_device_class_audio10_control_sam_freq_types = g_audio_sam_freq_types;
    g_audio_control.ux_device_class_audio10_control_sam_freq = AUDIO_SAMPLE_RATE;
    g_audio_control.ux_device_class_audio10_control_fu_id = AUDIO_FEATURE_UNIT_ID;
    g_audio_control.ux_device_class_audio10_control_mute[0] = 0u;
    g_audio_control.ux_device_class_audio10_control_volume_min[0] = -4096; /* -16 dB */
    g_audio_control.ux_device_class_audio10_control_volume_max[0] = 0;     /* 0 dB */
    g_audio_control.ux_device_class_audio10_control_volume_res[0] = 256u;  /* 1 dB step */
    g_audio_control.ux_device_class_audio10_control_volume[0] = -512;      /* -2 dB */

    g_audio_control_group.ux_device_class_audio10_control_group_controls_nb = 1u;
    g_audio_control_group.ux_device_class_audio10_control_group_controls = &g_audio_control;

    static UX_DEVICE_CLASS_AUDIO_STREAM_PARAMETER stream_param[1];
    memset(stream_param, 0, sizeof(stream_param));
    stream_param[0].ux_device_class_audio_stream_parameter_thread_stack_size = AUDIO_STREAM_STACK;
    stream_param[0].ux_device_class_audio_stream_parameter_thread_entry =
        ux_device_class_audio_write_thread_entry;
    stream_param[0]
        .ux_device_class_audio_stream_parameter_callbacks.ux_device_class_audio_stream_change =
        audio_stream_change;
    stream_param[0]
        .ux_device_class_audio_stream_parameter_callbacks.ux_device_class_audio_stream_frame_done =
        audio_stream_frame_done;
    stream_param[0].ux_device_class_audio_stream_parameter_max_frame_buffer_size = AUDIO_ISO_MPS;
    stream_param[0].ux_device_class_audio_stream_parameter_max_frame_buffer_nb =
        AUDIO_STREAM_FRAME_NB;

    static UX_DEVICE_CLASS_AUDIO_PARAMETER audio_param;
    memset(&audio_param, 0, sizeof(audio_param));
    audio_param.ux_device_class_audio_parameter_master_interface = 0u;
    audio_param.ux_device_class_audio_parameter_callbacks.ux_slave_class_audio_instance_activate =
        audio_instance_activate;
    audio_param.ux_device_class_audio_parameter_callbacks.ux_slave_class_audio_instance_deactivate =
        audio_instance_deactivate;
    audio_param.ux_device_class_audio_parameter_callbacks.ux_device_class_audio_control_process =
        audio_control_process;
    audio_param.ux_device_class_audio_parameter_streams_nb = 1u;
    audio_param.ux_device_class_audio_parameter_streams = stream_param;

    ux_example_stack_cfg_t cfg = {
        .pool = g_ux_pool,
        .pool_size = sizeof(g_ux_pool),
#ifdef WCH_USBX_FS
        .hs_framework = UX_NULL,
        .hs_framework_len = 0u,
#else
        .hs_framework = g_hs_framework,
        .hs_framework_len = sizeof(g_hs_framework),
#endif
        .fs_framework = g_fs_framework,
        .fs_framework_len = sizeof(g_fs_framework),
        .string_framework = g_string_framework,
        .string_framework_len = sizeof(g_string_framework) - 1u,
        .language_framework = ux_example_lang_en_us,
        .language_framework_len = sizeof(ux_example_lang_en_us),
        .change_callback = ux_example_device_change_callback,
    };

    EXAMPLE_CHECK(ux_example_stack_start(&cfg));
    EXAMPLE_CHECK(ux_device_stack_class_register(
        _ux_system_slave_class_audio_name, ux_device_class_audio_entry, 1u, 0u, &audio_param));
    EXAMPLE_CHECK(ux_example_dcd_start(0u));
    EXAMPLE_LOG_INFO(TAG, "USBX Audio 1.0 registered (16000 Hz mono PCM)");

    ULONG ticks = 0u;
    for (;;)
    {
        UINT status = tx_semaphore_get(&g_audio_wake, example_ms_to_ticks(1000u));
        UX_DEVICE_CLASS_AUDIO_STREAM *stream = g_audio_stream;
        if (stream == UX_NULL)
        {
            example_platform_heartbeat(++ticks);
            continue;
        }
        if (status == TX_NO_INSTANCE)
        {
            EXAMPLE_LOG_WARN(TAG, "Audio waiting for ISO IN, frames=%lu empty=%lu", g_frames_done,
                             g_empty_frames);
            continue;
        }
        EXAMPLE_CHECK(status);

        /* 仅这个工作线程写帧。Alt 1 预填全部四格，之后每次传输完成补一帧。 */
        UINT starting = g_start_pending;
        g_start_pending = UX_FALSE;
        UINT count = starting ? AUDIO_STREAM_FRAME_NB : 1u;
        for (UINT i = 0u; i < count; ++i)
        {
            status = audio_write_frame(stream);
            if (status != UX_SUCCESS)
                break;
        }
        if (starting && status == UX_SUCCESS)
            status = ux_device_class_audio_transmission_start(stream);
        if (status == UX_SUCCESS)
            example_platform_heartbeat(g_frames_done);
        else if (starting || status != UX_BUFFER_OVERFLOW)
        {
            g_audio_stream = UX_NULL;
            EXAMPLE_LOG_ERR(TAG, "Audio queue/start failed (%s), reopen stream",
                            ux_example_status_str(status));
        }
    }
}

UINT example_init(void)
{
    return tx_thread_create(&g_worker_thread, "ux_audio", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), UX_EX_WORKER_PRIORITY, UX_EX_CTRL_PRIORITY,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
