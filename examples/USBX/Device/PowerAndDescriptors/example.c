/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief USBX 电源管理与完整描述符示例：自供电/远程唤醒属性、Suspend/Resume 回调与 Host Wakeup。
 * @details 演示内容：
 *          1. 完整 USB 2.0 描述符集合：Device + Qualifier + Config(bmAttributes=0xE0
 * 自供电+远程唤醒)
 *             + IAD + 6 组多索引字符串描述符（厂商、产品、序列号、配置名、接口名）；
 *          2. 挂接 ux_example_state_set_hook() 观察 CONFIGURED / SUSPENDED / RESUMED / REMOVED
 * 变迁；
 *          3. 设备进入挂起态且主机使能 DEVICE_REMOTE_WAKEUP 时调用 ux_device_stack_host_wakeup()；
 *          4. 主机向 CDC 虚拟串口发送任意字节即可即时回传当前速率、供电模式与电源事件统计摘要。
 */
#include "ux_example_common.h"
#include "ux_device_class_cdc_acm.h"

#define TAG "UX_PWR_DESC"

enum
{
    PWR_EP_OUT = 0x01u,
    PWR_EP_IN = 0x82u,
    PWR_EP_NOTIFY = 0x83u,
    PWR_CONFIG_TOTAL_LEN = 75u,
    /* bmAttributes = 0xE0: bit7 固定 1 | bit6 自供电 (0x40) | bit5 远程唤醒 (0x20)。 */
    PWR_CFG_ATTR = 0xE0u,
    PWR_MAX_POWER_2MA = 50u, /* 100 mA */
#ifdef WCH_USBX_H417
    PWR_POOL_SIZE = 12288u,
    PWR_BUF_SIZE = 1024u,
#else
    PWR_POOL_SIZE = 3072u,
    PWR_BUF_SIZE = 512u,
#endif
};

_Static_assert((PWR_BUF_SIZE % UX_EX_BULK_MPS) == 0u,
               "CDC OUT buffer must be a multiple of bulk max packet size");

/* clang-format off */
#define PWR_CONFIG_DESC(bulk_mps, int_interval)                                                    \
    UX_EX_CONFIG_DESC(PWR_CONFIG_TOTAL_LEN, 2u, 1u, 4u, PWR_CFG_ATTR, PWR_MAX_POWER_2MA),          \
    UX_EX_IAD_DESC(0u, 2u, 0x02u, 0x02u, 0x01u, 5u),                                               \
    UX_EX_INTERFACE_DESC(0u, 0u, 1u, 0x02u, 0x02u, 0x01u, 5u),                                     \
    UX_EX_CDC_FUNC_DESCS(0u, 1u),                                                                  \
    UX_EX_ENDPOINT_DESC(PWR_EP_NOTIFY, UX_INTERRUPT_ENDPOINT, 16u, (int_interval)),                \
    UX_EX_INTERFACE_DESC(1u, 0u, 2u, 0x0Au, 0x00u, 0x00u, 6u),                                     \
    UX_EX_ENDPOINT_DESC(PWR_EP_OUT, UX_BULK_ENDPOINT, (bulk_mps), 0u),                             \
    UX_EX_ENDPOINT_DESC(PWR_EP_IN, UX_BULK_ENDPOINT, (bulk_mps), 0u)

#ifdef WCH_USBX_FS
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE50u, 0x0200u, 1u, 2u, 3u, 1u),
    PWR_CONFIG_DESC(64u, 16u),
};
#else
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE50u, 0x0200u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0xEFu, 0x02u, 0x01u, 1u),
    PWR_CONFIG_DESC(64u, 16u),
};

static UCHAR g_hs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE50u, 0x0200u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0xEFu, 0x02u, 0x01u, 1u),
    PWR_CONFIG_DESC(512u, 8u),
};
#endif

/* 多索引字符串框架：1=厂商 2=产品 3=序列号 4=配置名 5=CDC 控制接口名 6=CDC 数据接口名。 */
static UCHAR g_string_framework[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x13" "WCH USBX Power Demo"
    "\x09\x04\x03\x0a" "WCHPWR0100"
    "\x09\x04\x04\x0f" "SelfPowered+RWU"
    "\x09\x04\x05\x0b" "CDC Control"
    "\x09\x04\x06\x08" "CDC Data";
/* clang-format on */

static UX_EX_POOL_ATTR UCHAR g_ux_pool[PWR_POOL_SIZE];
static UX_EX_DMA_ALIGN UCHAR g_rx_buf[PWR_BUF_SIZE];
static UX_EX_DMA_ALIGN UCHAR g_tx_buf[256];

static UX_SLAVE_CLASS_CDC_ACM *volatile g_cdc_acm;
static volatile ULONG g_wakeup_attempts;
static volatile ULONG g_status_queries;

static TX_EVENT_FLAGS_GROUP g_pwr_events;
static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[UX_EX_STACK_MEDIUM];

enum
{
    PWR_EVT_SUSPENDED = 1u << 0,
    PWR_EVT_RESUMED = 1u << 1,
    PWR_EVT_CONFIGURED = 1u << 2,
};

static const char *speed_str(ULONG speed)
{
    switch (speed)
    {
    case UX_HIGH_SPEED_DEVICE:
        return "HS(480M)";
    case UX_FULL_SPEED_DEVICE:
        return "FS(12M)";
    default:
        return "LS/UNDEF";
    }
}

/** @brief 安全向固定缓冲区追加字符串（保证不越界，避免引入重型 libc snprintf）。 */
static size_t tx_buf_append_str(UCHAR *buf, size_t cap, size_t pos, const char *str)
{
    while (str != NULL && *str != '\0' && pos < cap)
    {
        buf[pos++] = (UCHAR)(*str++);
    }
    return pos;
}

/** @brief 安全向固定缓冲区追加无符号十进制整数。 */
static size_t tx_buf_append_u32(UCHAR *buf, size_t cap, size_t pos, ULONG val)
{
    char digits[10];
    size_t n = 0u;
    if (val == 0u)
    {
        digits[n++] = '0';
    }
    else
    {
        while (val != 0u && n < sizeof(digits))
        {
            digits[n++] = (char)('0' + (val % 10u));
            val /= 10u;
        }
    }
    while (n > 0u && pos < cap)
    {
        buf[pos++] = (UCHAR)digits[--n];
    }
    return pos;
}

/** @brief 将当前速度、供电模式与电源事件统计安全格式化到 g_tx_buf。 */
static ULONG format_power_summary(UCHAR *buf, size_t cap, const ux_example_state_t *s)
{
    size_t pos = 0u;
    pos = tx_buf_append_str(buf, cap, pos, "speed=");
    pos = tx_buf_append_str(buf, cap, pos, speed_str(_ux_system_slave->ux_system_slave_speed));
    pos = tx_buf_append_str(buf, cap, pos, " power=");
    pos = tx_buf_append_str(
        buf, cap, pos,
        _ux_system_slave->ux_system_slave_power_state == UX_DEVICE_SELF_POWERED ? "SELF" : "BUS");
    pos = tx_buf_append_str(buf, cap, pos, " rwu_cap=");
    pos = tx_buf_append_u32(buf, cap, pos,
                            _ux_system_slave->ux_system_slave_remote_wakeup_capability);
    pos = tx_buf_append_str(buf, cap, pos, " rwu_en=");
    pos = tx_buf_append_u32(buf, cap, pos, _ux_system_slave->ux_system_slave_remote_wakeup_enabled);
    pos = tx_buf_append_str(buf, cap, pos, " cfg=");
    pos = tx_buf_append_u32(buf, cap, pos, s->configured_count);
    pos = tx_buf_append_str(buf, cap, pos, " susp=");
    pos = tx_buf_append_u32(buf, cap, pos, s->suspend_count);
    pos = tx_buf_append_str(buf, cap, pos, " res=");
    pos = tx_buf_append_u32(buf, cap, pos, s->resume_count);
    pos = tx_buf_append_str(buf, cap, pos, " disc=");
    pos = tx_buf_append_u32(buf, cap, pos, s->disconnect_count);
    pos = tx_buf_append_str(buf, cap, pos, "\r\n");
    return (ULONG)pos;
}

/** @brief 设备电源与连接状态观察钩子，通知工作线程处理 Suspend/Resume 事件。 */
static void power_state_hook(ULONG event)
{
    if (event == UX_DEVICE_SUSPENDED)
    {
        (void)tx_event_flags_set(&g_pwr_events, PWR_EVT_SUSPENDED, TX_OR);
    }
    else if (event == UX_DEVICE_RESUMED)
    {
        (void)tx_event_flags_set(&g_pwr_events, PWR_EVT_RESUMED, TX_OR);
    }
    else if (event == UX_DEVICE_CONFIGURED)
    {
        (void)tx_event_flags_set(&g_pwr_events, PWR_EVT_CONFIGURED, TX_OR);
    }
}

static void pwr_cdc_activate(VOID *instance)
{
    UX_SLAVE_CLASS_CDC_ACM *cdc = (UX_SLAVE_CLASS_CDC_ACM *)instance;
    EXAMPLE_CHECK(ux_device_class_cdc_acm_ioctl(cdc, UX_SLAVE_CLASS_CDC_ACM_IOCTL_SET_READ_TIMEOUT,
                                                (VOID *)(uintptr_t)example_ms_to_ticks(200u)));
    g_cdc_acm = cdc;
    ux_example_state_notify(UX_DEVICE_CONFIGURED);
    EXAMPLE_LOG_INFO(
        TAG, "configured: speed=%s power=%s rwu_cap=%lu rwu_en=%lu",
        speed_str(_ux_system_slave->ux_system_slave_speed),
        _ux_system_slave->ux_system_slave_power_state == UX_DEVICE_SELF_POWERED ? "SELF" : "BUS",
        _ux_system_slave->ux_system_slave_remote_wakeup_capability,
        _ux_system_slave->ux_system_slave_remote_wakeup_enabled);
}

static void pwr_cdc_deactivate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    g_cdc_acm = UX_NULL;
    EXAMPLE_LOG_INFO(TAG, "CDC interface deactivated");
}

/** @brief 演示挂起状态下发起远程唤醒（需主机下发 SET_FEATURE(DEVICE_REMOTE_WAKEUP) 且 DCD 支持）。
 */
static void try_remote_wakeup(void)
{
    const ux_example_state_t *st = ux_example_state_get();
    if (!st->suspended || !_ux_system_slave->ux_system_slave_remote_wakeup_enabled)
    {
        return;
    }

    EXAMPLE_LOG_INFO(TAG, "device suspended: rwu_cap=%lu rwu_en=%lu, waiting 2s before wakeup demo",
                     _ux_system_slave->ux_system_slave_remote_wakeup_capability,
                     _ux_system_slave->ux_system_slave_remote_wakeup_enabled);
    tx_thread_sleep(example_ms_to_ticks(2000u));

    /* 延时期间主机可能已恢复通信或撤销远程唤醒授权。 */
    if (!st->suspended || !_ux_system_slave->ux_system_slave_remote_wakeup_enabled)
    {
        return;
    }

    ++g_wakeup_attempts;
    UINT status = ux_device_stack_host_wakeup();
    if (status == UX_SUCCESS)
    {
        EXAMPLE_LOG_INFO(TAG, "ux_device_stack_host_wakeup() succeeded (attempt=%lu)",
                         g_wakeup_attempts);
    }
    else
    {
        /* WCH 当前 DCD 尚未实现远程唤醒 K 状态驱动，返回 UX_FUNCTION_NOT_SUPPORTED 属预期行为。 */
        EXAMPLE_LOG_WARN(TAG, "ux_device_stack_host_wakeup() -> %s (0x%02x)",
                         ux_example_status_str(status), status);
    }
}

static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    static UX_SLAVE_CLASS_CDC_ACM_PARAMETER cdc_param = {
        .ux_slave_class_cdc_acm_instance_activate = pwr_cdc_activate,
        .ux_slave_class_cdc_acm_instance_deactivate = pwr_cdc_deactivate,
        .ux_slave_class_cdc_acm_parameter_change = UX_NULL,
    };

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

    ux_example_state_set_hook(power_state_hook);
    EXAMPLE_CHECK(ux_example_stack_start(&cfg));
    EXAMPLE_CHECK(ux_device_stack_class_register(
        _ux_system_slave_class_cdc_acm_name, ux_device_class_cdc_acm_entry, 1u, 0u, &cdc_param));
    EXAMPLE_CHECK(ux_example_dcd_start(40u));
    EXAMPLE_LOG_INFO(TAG, "PowerAndDescriptors ready (bmAttributes=0x%02x SelfPowered+RWU)",
                     PWR_CFG_ATTR);

    ULONG tick_loops = 0u;
    for (;;)
    {
        ULONG flags = 0u;
        if (tx_event_flags_get(&g_pwr_events,
                               PWR_EVT_SUSPENDED | PWR_EVT_RESUMED | PWR_EVT_CONFIGURED,
                               TX_OR_CLEAR, &flags, TX_NO_WAIT) == TX_SUCCESS)
        {
            if ((flags & PWR_EVT_SUSPENDED) != 0u)
            {
                try_remote_wakeup();
            }
            if ((flags & PWR_EVT_RESUMED) != 0u)
            {
                EXAMPLE_LOG_INFO(TAG, "host resumed bus traffic");
            }
        }

        UX_SLAVE_CLASS_CDC_ACM *cdc = g_cdc_acm;
        if (cdc != UX_NULL)
        {
            ULONG actual = 0u;
            UINT st = ux_device_class_cdc_acm_read(cdc, g_rx_buf, sizeof(g_rx_buf), &actual);
            if ((st == UX_SUCCESS || st == UX_TRANSFER_TIMEOUT) && actual > 0u)
            {
                const ux_example_state_t *s = ux_example_state_get();
                ++g_status_queries;
                ULONG len = format_power_summary(g_tx_buf, sizeof(g_tx_buf), s);
                if (len > 0u)
                {
                    ULONG sent = 0u;
                    (void)ux_device_class_cdc_acm_write(cdc, g_tx_buf, len, &sent);
                }
                example_platform_heartbeat(g_status_queries);
            }
        }
        else
        {
            tx_thread_sleep(example_ms_to_ticks(200u));
            ++tick_loops;
            example_platform_heartbeat(tick_loops);
        }
    }
}

UINT example_init(void)
{
    UINT status = tx_event_flags_create(&g_pwr_events, "ux_pwr_evt");
    if (status != TX_SUCCESS)
    {
        return status;
    }
    return tx_thread_create(&g_worker_thread, "ux_pwr", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), UX_EX_WORKER_PRIORITY, UX_EX_CTRL_PRIORITY,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
