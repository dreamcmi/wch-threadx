/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ux_example_common.c
 * @brief USBX 设备示例公共层实现：协议栈装配、WCH USBFS/USBHS DCD 启动与状态跟踪。
 */
#include "ux_example_common.h"

#ifdef WCH_USBX_FS
#include "wch_usbfs.h"
#else
#include "wch_usbhs.h"
#endif

#define UX_COMMON_TAG "UX_COMMON"

UCHAR ux_example_lang_en_us[2] = {0x09u, 0x04u};

static ux_example_state_t g_ux_state;
static void (*g_ux_state_hook)(ULONG event);

const char *ux_example_event_str(ULONG event)
{
    switch (event)
    {
    case UX_DEVICE_RESET:
        return "RESET";
    case UX_DEVICE_ATTACHED:
        return "ATTACHED";
    case UX_DEVICE_ADDRESSED:
        return "ADDRESSED";
    case UX_DEVICE_CONFIGURED:
        return "CONFIGURED";
    case UX_DEVICE_SUSPENDED:
        return "SUSPENDED";
    case UX_DEVICE_RESUMED:
        return "RESUMED";
    case UX_DEVICE_REMOVED:
        return "REMOVED";
    case UX_DEVICE_FORCE_DISCONNECT:
        return "FORCE_DISCONNECT";
    default:
        return "UNKNOWN";
    }
}

const char *ux_example_status_str(UINT status)
{
    switch (status)
    {
    case UX_SUCCESS:
        return "UX_SUCCESS";
    case UX_ERROR:
        return "UX_ERROR";
    case UX_BUSY:
        return "UX_BUSY";
    case UX_MEMORY_INSUFFICIENT:
        return "UX_MEMORY_INSUFFICIENT";
    case UX_INVALID_PARAMETER:
        return "UX_INVALID_PARAMETER";
    case UX_FUNCTION_NOT_SUPPORTED:
        return "UX_FUNCTION_NOT_SUPPORTED";
    case UX_TRANSFER_TIMEOUT:
        return "UX_TRANSFER_TIMEOUT";
    case UX_TRANSFER_BUS_RESET:
        return "UX_TRANSFER_BUS_RESET";
    case UX_TRANSFER_NOT_READY:
        return "UX_TRANSFER_NOT_READY";
    case UX_TRANSFER_NO_ANSWER:
        return "UX_TRANSFER_NO_ANSWER";
    case UX_CONFIGURATION_HANDLE_UNKNOWN:
        return "UX_CONFIGURATION_HANDLE_UNKNOWN";
    case UX_BUFFER_OVERFLOW:
        return "UX_BUFFER_OVERFLOW";
    default:
        return "UX_OTHER";
    }
}

static void record_device_event(ULONG event)
{
    g_ux_state.device_state = event;
    switch (event)
    {
    case UX_DEVICE_ATTACHED:
        /* 主机撤销配置后仍可能保持物理连接，不能计作断线。 */
        g_ux_state.configured = 0u;
        g_ux_state.suspended = 0u;
        break;
    case UX_DEVICE_CONFIGURED:
        g_ux_state.configured = 1u;
        g_ux_state.suspended = 0u;
        ++g_ux_state.configured_count;
        break;
    case UX_DEVICE_SUSPENDED:
        g_ux_state.suspended = 1u;
        ++g_ux_state.suspend_count;
        break;
    case UX_DEVICE_RESUMED:
        g_ux_state.suspended = 0u;
        ++g_ux_state.resume_count;
        break;
    case UX_DEVICE_REMOVED:
    case UX_DEVICE_RESET:
    case UX_DEVICE_FORCE_DISCONNECT:
        g_ux_state.configured = 0u;
        g_ux_state.suspended = 0u;
        ++g_ux_state.disconnect_count;
        break;
    default:
        break;
    }

    if (g_ux_state_hook != NULL)
    {
        g_ux_state_hook(event);
    }
}

UINT ux_example_device_change_callback(ULONG event)
{
    record_device_event(event);
    EXAMPLE_LOG_INFO(UX_COMMON_TAG, "device event=%s (cfg=%lu susp=%lu res=%lu disc=%lu)",
                     ux_example_event_str(event), g_ux_state.configured_count,
                     g_ux_state.suspend_count, g_ux_state.resume_count,
                     g_ux_state.disconnect_count);
    return UX_SUCCESS;
}

void ux_example_state_notify(ULONG event)
{
    record_device_event(event);
}

void ux_example_state_set_hook(void (*hook)(ULONG event))
{
    g_ux_state_hook = hook;
}

const ux_example_state_t *ux_example_state_get(void)
{
    return &g_ux_state;
}

UINT ux_example_stack_start(const ux_example_stack_cfg_t *cfg)
{
    if (cfg == NULL || cfg->pool == NULL || cfg->pool_size == 0u || cfg->fs_framework == NULL ||
        cfg->fs_framework_len == 0u)
    {
        return UX_INVALID_PARAMETER;
    }

    memset(&g_ux_state, 0, sizeof(g_ux_state));

#ifdef UX_EX_SEPARATE_DMA_POOL
    /* Audio 和 Video 各有一个等时 IN 端点。两块请求缓冲之外为 USBX 分配头和对齐留空间。 */
    static UX_EX_DMA_ALIGN UCHAR endpoint_pool[UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH +
                                               UX_SLAVE_REQUEST_DATA_MAX_LENGTH + 512u];
    UINT status =
        ux_system_initialize(cfg->pool, cfg->pool_size, endpoint_pool, sizeof(endpoint_pool));
#else
    UINT status = ux_system_initialize(cfg->pool, cfg->pool_size, UX_NULL, 0u);
#endif
    if (status != UX_SUCCESS)
    {
        EXAMPLE_LOG_ERR(UX_COMMON_TAG, "ux_system_initialize failed: %s (0x%02x)",
                        ux_example_status_str(status), status);
        return status;
    }

#ifdef WCH_USBX_FS
    UCHAR *hs_ptr = UX_NULL;
    ULONG hs_len = 0u;
#else
    UCHAR *hs_ptr = cfg->hs_framework;
    ULONG hs_len = cfg->hs_framework_len;
#endif

    UCHAR *lang_ptr =
        cfg->language_framework != NULL ? cfg->language_framework : ux_example_lang_en_us;
    ULONG lang_len = cfg->language_framework != NULL ? cfg->language_framework_len
                                                     : sizeof(ux_example_lang_en_us);
    UINT (*cb)(ULONG) =
        cfg->change_callback != NULL ? cfg->change_callback : ux_example_device_change_callback;

    status = ux_device_stack_initialize(hs_ptr, hs_len, cfg->fs_framework, cfg->fs_framework_len,
                                        cfg->string_framework, cfg->string_framework_len, lang_ptr,
                                        lang_len, cb);
    if (status != UX_SUCCESS)
    {
        EXAMPLE_LOG_ERR(UX_COMMON_TAG, "ux_device_stack_initialize failed: %s (0x%02x)",
                        ux_example_status_str(status), status);
    }
    return status;
}

UINT ux_example_dcd_start(UINT rx_gap_us)
{
    /* 移植到 STM32（如 STM32H7/U5/F4）时，将下面 WCH DCD 启动替换为：
     *   ux_dcd_stm32_initialize((ULONG)USB_OTG_FS, (ULONG)&hpcd_USB_OTG_FS);
     *   HAL_PCD_Start(&hpcd_USB_OTG_FS);
     * 上层全部描述符、类注册与线程逻辑无需修改。
     */
#ifdef WCH_USBX_FS
    EXAMPLE_UNUSED(rx_gap_us);
    EXAMPLE_LOG_INFO(UX_COMMON_TAG, "starting WCH USBFS device controller");
    return wch_usbfs_start();
#else
#ifdef WCH_USBX_H417
    /* CH32H417 P2 高速口与调试口共用 PB8/PB9，切换引脚前预留 5 秒调试接入窗口。 */
    EXAMPLE_LOG_INFO(UX_COMMON_TAG, "H417 P2 USBHS debug window: waiting 5s before attach...");
    UINT sleep_status = tx_thread_sleep(5u * TX_TIMER_TICKS_PER_SECOND);
    if (sleep_status != TX_SUCCESS)
    {
        return UX_ERROR;
    }
#endif
#ifdef WCH_USBHS_RX_GAP
    if (rx_gap_us > 0u)
    {
        UINT gap_status = wch_usbhs_set_rx_gap(rx_gap_us);
        if (gap_status != UX_SUCCESS)
        {
            return gap_status;
        }
    }
#else
    EXAMPLE_UNUSED(rx_gap_us);
#endif
    EXAMPLE_LOG_INFO(UX_COMMON_TAG, "starting WCH USBHS device controller");
    return wch_usbhs_start();
#endif
}
