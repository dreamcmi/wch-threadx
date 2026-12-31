/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief USBX Video（UVC 1.1）视频流设备示例：描述符、Probe/Commit 协商与灰度条帧提交。
 * @details 使用 Eclipse ThreadX USBX 官方 Video 设备类 API：
 *          - VC 接口 0（Camera Terminal + USB Streaming Output Terminal）+ VS 接口 1（Alt 0/1）；
 *          - 实现 UVC 1.1 VS_PROBE_CONTROL / VS_COMMIT_CONTROL 协商回调；
 *          - 激活视频流后通过 ux_device_class_video_write_payload_get/commit() 提交带 UVC 头部的
 *            160x120 YUY2 合成灰度条视频负载。
 *
 *          按 USBFS 端点容量和实际总线速率选择帧率，USBHS 回落到全速时使用全速参数。
 */
#include "ux_example_common.h"
#include "ux_device_class_video.h"

#define TAG "UX_VIDEO_UVC"

enum
{
#ifdef WCH_USBX_FS
    /* USBFS 统一用 EP3，支持大包的控制器可在此端点写 16 位发送长度。 */
    UVC_EP_ISO_IN = 0x83u,
#else
    UVC_EP_ISO_IN = 0x81u,
#endif
    UVC_WIDTH = 160u,
    UVC_HEIGHT = 120u,
#ifdef WCH_USBFS_ISO_SMALL
    /* 64 字节端点保留原分辨率，每帧分 1000 包，每包连头部共 38 或 42 字节。 */
    UVC_ISO_MPS_FS = 64u,
    UVC_FPS_FS = 1u,
#else
    UVC_ISO_MPS_FS = 256u,
    UVC_FPS_FS = 5u,
#endif
    UVC_ISO_MPS_HS = 512u,
    UVC_FPS_HS = 15u,
    UVC_FRAME_BYTES = UVC_WIDTH * UVC_HEIGHT * 2u, /* YUY2: 16 bpp = 38400 B */
    UVC_GROUP_BYTES = 4u,                          /* 每组包含两个像素 Y0 U Y1 V */
    UVC_SECOND = 10000000u,                        /* UVC 时间单位为 100 ns */
    UVC_INTERVAL_FS = 1u,                          /* 每 1 ms 一包 */
    UVC_INTERVAL_HS = 3u,                          /* 每 4 个 125 us 微帧一包 */
    UVC_PACKETS_PER_SEC_FS = 1000u >> (UVC_INTERVAL_FS - 1u),
    UVC_PACKETS_PER_SEC_HS = 8000u >> (UVC_INTERVAL_HS - 1u),
#ifdef WCH_USBX_FS
    UVC_PAYLOAD_SIZE = UVC_ISO_MPS_FS,
#else
    UVC_PAYLOAD_SIZE = UVC_ISO_MPS_HS,
#endif
    UVC_VC_CS_TOTAL_LEN = 40u,
    UVC_VS_CS_TOTAL_LEN = 77u,
    UVC_CONFIG_TOTAL_LEN = 168u,
    UVC_PAYLOAD_HEADER_LEN = 2u,
    UVC_PAYLOAD_COUNT = 2u,
    UVC_GET_LEN = 0x85u,
#ifdef WCH_USBX_H417
    UVC_POOL_SIZE = 16384u,
    UVC_STREAM_STACK = 2048u,
#elif WCH_RAM_KB <= 12
    UVC_POOL_SIZE = 3456u,
    UVC_STREAM_STACK = 1024u,
#else
    UVC_POOL_SIZE = WCH_RAM_KB <= 20 ? 6144u : 7168u,
    UVC_STREAM_STACK = 1024u,
#endif
};

/* 每包扣除 UVC 头后只能放整数个 YUY2 像素组。按一帧能获得的最少包数校验。 */
#define UVC_PIXEL_BYTES(mps) (((mps) - UVC_PAYLOAD_HEADER_LEN) / UVC_GROUP_BYTES * UVC_GROUP_BYTES)
_Static_assert(UVC_FRAME_BYTES <=
                   UVC_PIXEL_BYTES(UVC_ISO_MPS_FS) * (UVC_PACKETS_PER_SEC_FS / UVC_FPS_FS),
               "Insufficient FS video bandwidth");
_Static_assert(UVC_FRAME_BYTES <=
                   UVC_PIXEL_BYTES(UVC_ISO_MPS_HS) * (UVC_PACKETS_PER_SEC_HS / UVC_FPS_HS),
               "Insufficient HS video bandwidth");
_Static_assert(UVC_PAYLOAD_SIZE <= UX_SLAVE_REQUEST_DATA_MAX_LENGTH,
               "Video packet exceeds USBX buffer");

/* clang-format off */
/* YUY2 格式 GUID: 32595559-0000-0010-8000-00AA00389B71 */
#define UVC_GUID_YUY2                                                                              \
    0x59u, 0x55u, 0x59u, 0x32u, 0x00u, 0x00u, 0x10u, 0x00u,                                        \
    0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u

#define UVC_CONFIG_DESC(iso_mps, interval, fps)                                                    \
    /* 配置描述符 (9 B) */                                                                         \
    UX_EX_CONFIG_DESC(UVC_CONFIG_TOTAL_LEN, 2u, 1u, 0u, 0x80u, 50u),                               \
    /* IAD 绑定 VC 接口 0 与 VS 接口 1 到同一个 Video 类实例 (8 B) */                               \
    UX_EX_IAD_DESC(0u, 2u, UX_DEVICE_CLASS_VIDEO_CC_VIDEO,                                         \
                   UX_DEVICE_CLASS_VIDEO_SC_INTERFACE_COLLECTION, 0x00u, 0u),                      \
    /* 接口 0: Video Control (9 B) */                                                              \
    UX_EX_INTERFACE_DESC(0u, 0u, 0u, UX_DEVICE_CLASS_VIDEO_CC_VIDEO,                               \
                         UX_DEVICE_CLASS_VIDEO_SC_CONTROL, 0x00u, 0u),                             \
    /* CS VC Header (13 B) */                                                                      \
    13u, UX_DEVICE_CLASS_VIDEO_CS_INTERFACE, UX_DEVICE_CLASS_VIDEO_VC_HEADER,                      \
        UX_EX_LE16(0x0110u), UX_EX_LE16(UVC_VC_CS_TOTAL_LEN), UX_EX_LE32(48000000u), 1u, 1u,       \
    /* CS VC Input Terminal: Camera (18 B)，UVC 1.1 的三字节控制位图 */                             \
    18u, UX_DEVICE_CLASS_VIDEO_CS_INTERFACE, UX_DEVICE_CLASS_VIDEO_VC_INPUT_TERMINAL,              \
        1u, UX_EX_LE16(UX_DEVICE_CLASS_VIDEO_ITT_CAMERA), 0u, 0u,                                  \
        UX_EX_LE16(0u), UX_EX_LE16(0u), UX_EX_LE16(0u), 3u, 0x00u, 0x00u, 0x00u,                   \
    /* CS VC Output Terminal: USB Streaming (9 B) */                                               \
    9u, UX_DEVICE_CLASS_VIDEO_CS_INTERFACE, UX_DEVICE_CLASS_VIDEO_VC_OUTPUT_TERMINAL,              \
        2u, UX_EX_LE16(UX_DEVICE_CLASS_VIDEO_TT_STREAMING), 0u, 1u, 0u,                            \
    /* 接口 1 Alt 0: Video Streaming 零带宽空闲态 (9 B) */                                          \
    UX_EX_INTERFACE_DESC(1u, 0u, 0u, UX_DEVICE_CLASS_VIDEO_CC_VIDEO,                               \
                         UX_DEVICE_CLASS_VIDEO_SC_STREAMING, 0x00u, 0u),                           \
    /* CS VS Input Header (14 B) */                                                                \
    14u, UX_DEVICE_CLASS_VIDEO_CS_INTERFACE, UX_DEVICE_CLASS_VIDEO_VS_INPUT_HEADER,                \
        1u, UX_EX_LE16(UVC_VS_CS_TOTAL_LEN), UVC_EP_ISO_IN, 0u, 2u, 0u, 0u, 0u, 1u, 0u,            \
    /* CS VS Uncompressed Format: YUY2 (27 B) */                                                   \
    27u, UX_DEVICE_CLASS_VIDEO_CS_INTERFACE, UX_DEVICE_CLASS_VIDEO_VS_FORMAT_UNCOMPRESSED,         \
        1u, 1u, UVC_GUID_YUY2, 16u, 1u, 0u, 0u, 0u, 0u,                                            \
    /* CS VS Uncompressed Frame: 160x120 (30 B) */                                                 \
    30u, UX_DEVICE_CLASS_VIDEO_CS_INTERFACE, UX_DEVICE_CLASS_VIDEO_VS_FRAME_UNCOMPRESSED,          \
        1u, 0u, UX_EX_LE16(UVC_WIDTH), UX_EX_LE16(UVC_HEIGHT),                                     \
        UX_EX_LE32(UVC_FRAME_BYTES * (fps) * 8u), UX_EX_LE32(UVC_FRAME_BYTES * (fps) * 8u),        \
        UX_EX_LE32(UVC_FRAME_BYTES), UX_EX_LE32(UVC_SECOND / (fps)),                               \
        1u, UX_EX_LE32(UVC_SECOND / (fps)),                                                        \
    /* CS VS Color Matching (6 B) */                                                               \
    6u, UX_DEVICE_CLASS_VIDEO_CS_INTERFACE, UX_DEVICE_CLASS_VIDEO_VS_COLORFORMAT, 1u, 1u, 4u,      \
    /* 接口 1 Alt 1: Video Streaming 活动态 (9 B) */                                                \
    UX_EX_INTERFACE_DESC(1u, 1u, 1u, UX_DEVICE_CLASS_VIDEO_CC_VIDEO,                               \
                         UX_DEVICE_CLASS_VIDEO_SC_STREAMING, 0x00u, 0u),                           \
    /* 等时 IN 端点描述符 (7 B) */                                                                 \
    UX_EX_ENDPOINT_DESC(UVC_EP_ISO_IN, (UX_ISOCHRONOUS_ENDPOINT | 0x04u), (iso_mps), (interval))

#ifdef WCH_USBX_FS
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE31u, 0x0100u, 1u, 2u, 3u, 1u),
    UVC_CONFIG_DESC(UVC_ISO_MPS_FS, UVC_INTERVAL_FS, UVC_FPS_FS),
};
_Static_assert(sizeof(g_fs_framework) == 18u + UVC_CONFIG_TOTAL_LEN, "FS UVC descriptor size");
#else
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE31u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0xEFu, 0x02u, 0x01u, 1u),
    UVC_CONFIG_DESC(UVC_ISO_MPS_FS, UVC_INTERVAL_FS, UVC_FPS_FS),
};

static UCHAR g_hs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE31u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0xEFu, 0x02u, 0x01u, 1u),
    UVC_CONFIG_DESC(UVC_ISO_MPS_HS, UVC_INTERVAL_HS, UVC_FPS_HS),
};
_Static_assert(sizeof(g_hs_framework) == 18u + 10u + UVC_CONFIG_TOTAL_LEN,
               "HS UVC descriptor size");
#endif

static UCHAR g_string_framework[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x12" "WCH USBX Video UVC"
    "\x09\x04\x03\x0a" "WCHUVC0100";
/* clang-format on */

static UX_EX_POOL_ATTR UCHAR g_ux_pool[UVC_POOL_SIZE];
static UX_DEVICE_CLASS_VIDEO_STREAM *volatile g_video_stream;
static volatile UINT g_start_pending;
static TX_SEMAPHORE g_video_wake;
static volatile ULONG g_payloads_done;

/* UVC 1.1 Probe/Commit 协商参数（34 字节标准结构）。 */
static UCHAR g_uvc_probe_commit[UX_DEVICE_CLASS_VIDEO_PROBE_COMMIT_LENGTH_1_1];

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[UX_EX_STACK_SMALL];

/** @brief 配置完成后按实际总线速率选择唯一的帧率与等时包长。 */
static void uvc_init_probe_defaults(void)
{
    UINT hs = _ux_system_slave->ux_system_slave_speed == UX_HIGH_SPEED_DEVICE;
    memset(g_uvc_probe_commit, 0, sizeof(g_uvc_probe_commit));
    /* bmHint.D0 表示帧间隔固定，格式、帧和最大负载与当前速率的描述符一致。 */
    g_uvc_probe_commit[UX_DEVICE_CLASS_VIDEO_PROBE_COMMIT_HINT_OFFSET] = 1u;
    g_uvc_probe_commit[UX_DEVICE_CLASS_VIDEO_PROBE_COMMIT_FORMAT_INDEX_OFFSET] = 1u;
    g_uvc_probe_commit[UX_DEVICE_CLASS_VIDEO_PROBE_COMMIT_FRAME_INDEX_OFFSET] = 1u;
    _ux_utility_long_put(
        &g_uvc_probe_commit[UX_DEVICE_CLASS_VIDEO_PROBE_COMMIT_FRAME_INTERVAL_OFFSET],
        UVC_SECOND / (hs ? UVC_FPS_HS : UVC_FPS_FS));
    _ux_utility_long_put(
        &g_uvc_probe_commit[UX_DEVICE_CLASS_VIDEO_PROBE_COMMIT_MAX_VIDEO_FRAME_SIZE_OFFSET],
        UVC_FRAME_BYTES);
    _ux_utility_long_put(
        &g_uvc_probe_commit[UX_DEVICE_CLASS_VIDEO_PROBE_COMMIT_MAX_PAYLOAD_TRANSFER_SIZE_OFFSET],
        hs ? UVC_ISO_MPS_HS : UVC_ISO_MPS_FS);
    _ux_utility_long_put(
        &g_uvc_probe_commit[UX_DEVICE_CLASS_VIDEO_PROBE_COMMIT_CLOCK_FREQUENCY_OFFSET], 48000000u);
    g_uvc_probe_commit[UX_DEVICE_CLASS_VIDEO_PROBE_COMMIT_FRAMING_INFO_OFFSET] =
        UX_DEVICE_CLASS_VIDEO_PROBE_COMMIT_CONTROL_FRAMING_INFO_FID_REQUIRED |
        UX_DEVICE_CLASS_VIDEO_PROBE_COMMIT_CONTROL_FRAMING_INFO_EOF_MAY_PRESENT;
}

static void video_activate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    uvc_init_probe_defaults();
    ux_example_state_notify(UX_DEVICE_CONFIGURED);
    EXAMPLE_LOG_INFO(TAG, "UVC 1.1 Video activated");
}

static void video_deactivate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    g_video_stream = UX_NULL;
    g_start_pending = UX_FALSE;
    EXAMPLE_LOG_INFO(TAG, "UVC 1.1 Video deactivated");
}

/** @brief 处理 Video Control 接口上的控制请求。 */
static UINT video_vc_request(UX_DEVICE_CLASS_VIDEO *video, UX_SLAVE_TRANSFER *transfer)
{
    EXAMPLE_UNUSED(transfer);
    ux_device_class_video_request_error_set(
        video, UX_DEVICE_CLASS_VIDEO_REQUEST_ERROR_CODE_INVALID_CONTROL);
    return UX_ERROR;
}

/** @brief 处理 Video Streaming 接口上的 Probe / Commit 协商请求。 */
static UINT video_vs_request(UX_DEVICE_CLASS_VIDEO_STREAM *stream, UX_SLAVE_TRANSFER *transfer)
{
    UCHAR request = transfer->ux_slave_transfer_request_setup[UX_SETUP_REQUEST];
    UCHAR cs = transfer->ux_slave_transfer_request_setup[UX_SETUP_VALUE + 1u];
    ULONG host_len =
        _ux_utility_short_get(&transfer->ux_slave_transfer_request_setup[UX_SETUP_LENGTH]);
    UCHAR *buf = transfer->ux_slave_transfer_request_data_pointer;

    if (cs != UX_DEVICE_CLASS_VIDEO_VS_PROBE_CONTROL &&
        cs != UX_DEVICE_CLASS_VIDEO_VS_COMMIT_CONTROL)
    {
        ux_device_class_video_request_error_set(
            stream->ux_device_class_video_stream_video,
            UX_DEVICE_CLASS_VIDEO_REQUEST_ERROR_CODE_INVALID_CONTROL);
        return UX_ERROR;
    }

    switch (request)
    {
    case UX_DEVICE_CLASS_VIDEO_SET_CUR:
        /* 仅支持一种格式。兼容 26 字节 Probe，按本速率的固定参数答复。 */
        if (host_len != transfer->ux_slave_transfer_request_actual_length ||
            (host_len != 26u && host_len != sizeof(g_uvc_probe_commit)))
        {
            return UX_ERROR;
        }
        if (cs == UX_DEVICE_CLASS_VIDEO_VS_COMMIT_CONTROL &&
            (buf[UX_DEVICE_CLASS_VIDEO_PROBE_COMMIT_FORMAT_INDEX_OFFSET] != 1u ||
             buf[UX_DEVICE_CLASS_VIDEO_PROBE_COMMIT_FRAME_INDEX_OFFSET] != 1u ||
             _ux_utility_long_get(&buf[UX_DEVICE_CLASS_VIDEO_PROBE_COMMIT_FRAME_INTERVAL_OFFSET]) !=
                 _ux_utility_long_get(
                     &g_uvc_probe_commit
                         [UX_DEVICE_CLASS_VIDEO_PROBE_COMMIT_FRAME_INTERVAL_OFFSET])))
        {
            ux_device_class_video_request_error_set(
                stream->ux_device_class_video_stream_video,
                UX_DEVICE_CLASS_VIDEO_REQUEST_ERROR_CODE_OUT_OF_RANGE);
            return UX_ERROR;
        }
        EXAMPLE_LOG_INFO(TAG, "UVC %s SET_CUR len=%lu",
                         cs == UX_DEVICE_CLASS_VIDEO_VS_PROBE_CONTROL ? "PROBE" : "COMMIT",
                         host_len);
        return UX_SUCCESS;

    case UVC_GET_LEN:
        _ux_utility_short_put(buf, sizeof(g_uvc_probe_commit));
        return ux_device_stack_transfer_request(transfer, host_len < 2u ? host_len : 2u, host_len);

    case UX_DEVICE_CLASS_VIDEO_GET_CUR:
    case UX_DEVICE_CLASS_VIDEO_GET_MIN:
    case UX_DEVICE_CLASS_VIDEO_GET_MAX:
    case UX_DEVICE_CLASS_VIDEO_GET_DEF:
    case UX_DEVICE_CLASS_VIDEO_GET_RES:
    {
        ULONG send_len =
            host_len < sizeof(g_uvc_probe_commit) ? host_len : sizeof(g_uvc_probe_commit);
        if (request == UX_DEVICE_CLASS_VIDEO_GET_RES)
            memset(buf, 0, send_len); /* 固定格式没有可调节的参数步长。 */
        else
            memcpy(buf, g_uvc_probe_commit, send_len);
        return ux_device_stack_transfer_request(transfer, send_len, host_len);
    }

    case UX_DEVICE_CLASS_VIDEO_GET_INFO:
        buf[0] = UX_DEVICE_CLASS_VIDEO_INFO_GET_REQUEST_SUPPORT |
                 UX_DEVICE_CLASS_VIDEO_INFO_SET_REQUEST_SUPPORT;
        return ux_device_stack_transfer_request(transfer, 1u, host_len);

    default:
        return UX_ERROR;
    }
}

/** @brief USBX 切换 Alt 时会清空负载，通知工作线程从一帧的开头重新预填。 */
static void video_stream_change(UX_DEVICE_CLASS_VIDEO_STREAM *stream, ULONG alternate_setting)
{
    g_video_stream = (alternate_setting == 1u) ? stream : UX_NULL;
    g_start_pending = (alternate_setting == 1u);
    tx_semaphore_put(&g_video_wake);
    EXAMPLE_LOG_INFO(TAG, "Video stream alternate setting -> %lu", alternate_setting);
}

/** @brief 由 USBX 写线程在一次传输结束后唤醒生产者，不按 RTOS 节拍轮询。 */
static void video_payload_done(UX_DEVICE_CLASS_VIDEO_STREAM *stream, ULONG length)
{
    if (stream == g_video_stream)
    {
        if (length != 0u)
        {
            ++g_payloads_done;
        }
        tx_semaphore_put(&g_video_wake);
    }
}

typedef struct
{
    ULONG offset;
    ULONG packets_left;
    ULONG remainder;
    UCHAR fid;
} uvc_frame_t;

/** @brief 每个服务周期提交一包完整的 YUY2 像素组，提交成功后再推进帧位置。 */
static UINT video_queue_payload(UX_DEVICE_CLASS_VIDEO_STREAM *stream, uvc_frame_t *frame)
{
    UCHAR *payload;
    ULONG max_len;
    UINT status = ux_device_class_video_write_payload_get(stream, &payload, &max_len);
    if (status != UX_SUCCESS)
    {
        return status;
    }

    UINT hs = _ux_system_slave->ux_system_slave_speed == UX_HIGH_SPEED_DEVICE;
    ULONG mps = hs ? UVC_ISO_MPS_HS : UVC_ISO_MPS_FS;
    ULONG packets = frame->packets_left;
    ULONG remainder = frame->remainder;
    if (packets == 0u)
    {
        /* 余数转入下一帧。高速每三帧分配 133、133、134 包，全速每帧 200 或 1000 包。 */
        ULONG fps = hs ? UVC_FPS_HS : UVC_FPS_FS;
        remainder += hs ? UVC_PACKETS_PER_SEC_HS : UVC_PACKETS_PER_SEC_FS;
        packets = remainder / fps;
        remainder %= fps;
    }

    ULONG groups = (UVC_FRAME_BYTES - frame->offset) / UVC_GROUP_BYTES;
    ULONG chunk = (groups / packets) * UVC_GROUP_BYTES;
    ULONG length = UVC_PAYLOAD_HEADER_LEN + chunk;
    if (chunk == 0u || length > mps || length > max_len)
    {
        return UX_ERROR;
    }

    /* 标准 UVC 头中的 EOH、FID、EOF 标志。每 15 行组成一条灰度带。 */
    payload[0] = UVC_PAYLOAD_HEADER_LEN;
    payload[1] = (UCHAR)(0x80u | frame->fid | (packets == 1u ? 0x02u : 0u));
    UCHAR *pixels = &payload[UVC_PAYLOAD_HEADER_LEN];
    for (ULONG i = 0u; i < chunk; i += UVC_GROUP_BYTES)
    {
        ULONG band = (frame->offset + i) / (UVC_WIDTH * 2u * 15u);
        UCHAR luma = (UCHAR)(16u + band * 31u);
        pixels[i] = luma;
        pixels[i + 1u] = 0x80u;
        pixels[i + 2u] = luma;
        pixels[i + 3u] = 0x80u;
    }

    status = ux_device_class_video_write_payload_commit(stream, length);
    if (status == UX_SUCCESS)
    {
        frame->remainder = remainder;
        frame->packets_left = packets - 1u;
        frame->offset += chunk;
        if (frame->packets_left == 0u)
        {
            frame->offset = 0u;
            frame->fid ^= 1u;
            example_platform_heartbeat(g_payloads_done);
        }
    }
    return status;
}

static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(tx_semaphore_create(&g_video_wake, "uvc_wake", 0u));

    static UX_DEVICE_CLASS_VIDEO_STREAM_PARAMETER stream_param[1];
    memset(stream_param, 0, sizeof(stream_param));
    stream_param[0].ux_device_class_video_stream_parameter_thread_stack_size = UVC_STREAM_STACK;
    stream_param[0].ux_device_class_video_stream_parameter_thread_entry =
        ux_device_class_video_write_thread_entry;
    stream_param[0]
        .ux_device_class_video_stream_parameter_callbacks.ux_device_class_video_stream_change =
        video_stream_change;
    stream_param[0]
        .ux_device_class_video_stream_parameter_callbacks.ux_device_class_video_stream_request =
        video_vs_request;
    stream_param[0]
        .ux_device_class_video_stream_parameter_callbacks
        .ux_device_class_video_stream_payload_done = video_payload_done;
    stream_param[0].ux_device_class_video_stream_parameter_max_payload_buffer_size =
        UVC_PAYLOAD_SIZE;
    stream_param[0].ux_device_class_video_stream_parameter_max_payload_buffer_nb =
        UVC_PAYLOAD_COUNT;

    static UX_DEVICE_CLASS_VIDEO_PARAMETER video_param;
    memset(&video_param, 0, sizeof(video_param));
    video_param.ux_device_class_video_parameter_master_interface = 0u;
    video_param.ux_device_class_video_parameter_callbacks.ux_slave_class_video_instance_activate =
        video_activate;
    video_param.ux_device_class_video_parameter_callbacks.ux_slave_class_video_instance_deactivate =
        video_deactivate;
    video_param.ux_device_class_video_parameter_callbacks.ux_device_class_video_request =
        video_vc_request;
    video_param.ux_device_class_video_parameter_streams_nb = 1u;
    video_param.ux_device_class_video_parameter_streams = stream_param;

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
        _ux_system_device_class_video_name, ux_device_class_video_entry, 1u, 0u, &video_param));
    EXAMPLE_CHECK(ux_example_dcd_start(0u));
    EXAMPLE_LOG_INFO(TAG, "USBX UVC 1.1 registered (YUY2 160x120, EP=0x%02x)", UVC_EP_ISO_IN);

    uvc_frame_t frame = {0};
    ULONG idle_ticks = 0u;

    for (;;)
    {
        UINT status = tx_semaphore_get(&g_video_wake, example_ms_to_ticks(1000u));
        UX_DEVICE_CLASS_VIDEO_STREAM *stream = g_video_stream;
        if (stream == UX_NULL)
        {
            example_platform_heartbeat(++idle_ticks);
            continue;
        }
        if (status == TX_NO_INSTANCE)
        {
            EXAMPLE_LOG_WARN(TAG, "Video stream waiting for ISO IN completion");
            continue;
        }
        EXAMPLE_CHECK(status);

        /* 阈值保护取缓冲、填充和提交。切到 Alt 1 后先填满两格，避免写线程启动时欠载。 */
        if (g_start_pending)
        {
            g_start_pending = UX_FALSE;
            memset(&frame, 0, sizeof(frame));
            for (UINT i = 0u; i < UVC_PAYLOAD_COUNT; ++i)
            {
                status = video_queue_payload(stream, &frame);
                if (status != UX_SUCCESS)
                {
                    break;
                }
            }
            if (status == UX_SUCCESS)
            {
                status = ux_device_class_video_transmission_start(stream);
            }
        }
        else
        {
            status = video_queue_payload(stream, &frame);
            if (status == UX_BUFFER_OVERFLOW)
            {
                /* 主机快速切换 Alt 后可能还留有上次流的唤醒，当前两格均已填满。 */
                continue;
            }
        }
        if (status != UX_SUCCESS)
        {
            g_video_stream = UX_NULL;
            EXAMPLE_LOG_ERR(TAG, "Video queue/start failed (%s), reopen stream",
                            ux_example_status_str(status));
        }
    }
}

UINT example_init(void)
{
    return tx_thread_create(&g_worker_thread, "ux_video", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), UX_EX_WORKER_PRIORITY, UX_EX_CTRL_PRIORITY,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
