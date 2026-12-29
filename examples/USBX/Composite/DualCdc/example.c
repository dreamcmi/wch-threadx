/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief USBX 复合设备示例：双路 CDC ACM 虚拟串口（双 IAD、双类实例并行回显）。
 * @details 配置包含 4 个接口与 6 个端点（零拷贝 CDC ACM 路径，内存占用紧凑）：
 *          - IAD 0 绑定接口 0/1 -> CDC Port 0（EP1 OUT / EP2 IN / EP3 Notify IN）；
 *          - IAD 1 绑定接口 2/3 -> CDC Port 1（EP4 OUT / EP5 IN / EP6 Notify IN）；
 *          - 两个独立线程分别服务 COM 0 与 COM 1 的并行收发回显。
 */
#include "ux_example_common.h"
#include "ux_device_class_cdc_acm.h"

#define TAG "UX_DUAL_CDC"

enum
{
    CDC0_EP_OUT = 0x01u,
    CDC0_EP_IN = 0x82u,
    CDC0_EP_NOTIFY = 0x83u,
    CDC1_EP_OUT = 0x04u,
    CDC1_EP_IN = 0x85u,
    CDC1_EP_NOTIFY = 0x86u,
    DUAL_CDC_CONFIG_TOTAL_LEN = 141u,
    DUAL_CDC_FS_MPS = 64u,
    DUAL_CDC_HS_MPS = 512u,
#ifdef WCH_USBX_H417
    DUAL_CDC_POOL_SIZE = 16384u,
#else
    DUAL_CDC_POOL_SIZE = 4096u,
#endif
};

/* clang-format off */
#define DUAL_CDC_CONFIG_DESC(bulk_mps, int_interval)                                               \
    UX_EX_CONFIG_DESC(DUAL_CDC_CONFIG_TOTAL_LEN, 4u, 1u, 0u, 0x80u, 50u),                          \
    /* 串口 0：IAD 绑定接口 0 与接口 1 (66 B) */                                                    \
    UX_EX_IAD_DESC(0u, 2u, 0x02u, 0x02u, 0x01u, 4u),                                               \
    UX_EX_INTERFACE_DESC(0u, 0u, 1u, 0x02u, 0x02u, 0x01u, 4u),                                     \
    UX_EX_CDC_FUNC_DESCS(0u, 1u),                                                                  \
    UX_EX_ENDPOINT_DESC(CDC0_EP_NOTIFY, UX_INTERRUPT_ENDPOINT, 16u, (int_interval)),               \
    UX_EX_INTERFACE_DESC(1u, 0u, 2u, 0x0Au, 0x00u, 0x00u, 4u),                                     \
    UX_EX_ENDPOINT_DESC(CDC0_EP_OUT, UX_BULK_ENDPOINT, (bulk_mps), 0u),                            \
    UX_EX_ENDPOINT_DESC(CDC0_EP_IN, UX_BULK_ENDPOINT, (bulk_mps), 0u),                             \
    /* 串口 1：IAD 绑定接口 2 与接口 3 (66 B) */                                                    \
    UX_EX_IAD_DESC(2u, 2u, 0x02u, 0x02u, 0x01u, 5u),                                               \
    UX_EX_INTERFACE_DESC(2u, 0u, 1u, 0x02u, 0x02u, 0x01u, 5u),                                     \
    UX_EX_CDC_FUNC_DESCS(2u, 3u),                                                                  \
    UX_EX_ENDPOINT_DESC(CDC1_EP_NOTIFY, UX_INTERRUPT_ENDPOINT, 16u, (int_interval)),               \
    UX_EX_INTERFACE_DESC(3u, 0u, 2u, 0x0Au, 0x00u, 0x00u, 5u),                                     \
    UX_EX_ENDPOINT_DESC(CDC1_EP_OUT, UX_BULK_ENDPOINT, (bulk_mps), 0u),                            \
    UX_EX_ENDPOINT_DESC(CDC1_EP_IN, UX_BULK_ENDPOINT, (bulk_mps), 0u)

#ifdef WCH_USBX_FS
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE62u, 0x0100u, 1u, 2u, 3u, 1u),
    DUAL_CDC_CONFIG_DESC(DUAL_CDC_FS_MPS, 16u),
};
_Static_assert(sizeof(g_fs_framework) == 18u + DUAL_CDC_CONFIG_TOTAL_LEN, "FS Dual CDC size");
#else
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE62u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0xEFu, 0x02u, 0x01u, 1u),
    DUAL_CDC_CONFIG_DESC(DUAL_CDC_FS_MPS, 16u),
};

static UCHAR g_hs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE62u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0xEFu, 0x02u, 0x01u, 1u),
    DUAL_CDC_CONFIG_DESC(DUAL_CDC_HS_MPS, 8u),
};
_Static_assert(sizeof(g_hs_framework) == 18u + 10u + DUAL_CDC_CONFIG_TOTAL_LEN,
               "HS Dual CDC size");
#endif

static UCHAR g_string_framework[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x11" "WCH USBX Dual CDC"
    "\x09\x04\x03\x0a" "WCHDC00100"
    "\x09\x04\x04\x0a" "CDC Port 0"
    "\x09\x04\x05\x0a" "CDC Port 1";
/* clang-format on */

typedef struct
{
    UX_SLAVE_CLASS_CDC_ACM *volatile instance;
    volatile ULONG bytes_echoed;
} dual_cdc_port_t;

static UX_EX_POOL_ATTR UCHAR g_ux_pool[DUAL_CDC_POOL_SIZE];
static UX_EX_DMA_ALIGN UCHAR g_port_buf[2][DUAL_CDC_HS_MPS];
static dual_cdc_port_t g_ports[2];

static TX_THREAD g_port0_thread;
static TX_THREAD g_port1_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_port0_stack[UX_EX_STACK_MEDIUM];
static EXAMPLE_STACK_ALIGN UCHAR g_port1_stack[UX_EX_STACK_MEDIUM];

static void cdc0_activate(VOID *instance)
{
    UX_SLAVE_CLASS_CDC_ACM *cdc = (UX_SLAVE_CLASS_CDC_ACM *)instance;
    EXAMPLE_CHECK(ux_device_class_cdc_acm_ioctl(cdc, UX_SLAVE_CLASS_CDC_ACM_IOCTL_SET_READ_TIMEOUT,
                                                (VOID *)(uintptr_t)UX_EX_READ_TIMEOUT));
    g_ports[0].instance = cdc;
    ux_example_state_notify(UX_DEVICE_CONFIGURED);
    EXAMPLE_LOG_INFO(TAG, "CDC Port 0 activated (if 0/1)");
}

static void cdc0_deactivate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    g_ports[0].instance = UX_NULL;
    EXAMPLE_LOG_INFO(TAG, "CDC Port 0 deactivated");
}

static void cdc1_activate(VOID *instance)
{
    UX_SLAVE_CLASS_CDC_ACM *cdc = (UX_SLAVE_CLASS_CDC_ACM *)instance;
    EXAMPLE_CHECK(ux_device_class_cdc_acm_ioctl(cdc, UX_SLAVE_CLASS_CDC_ACM_IOCTL_SET_READ_TIMEOUT,
                                                (VOID *)(uintptr_t)UX_EX_READ_TIMEOUT));
    g_ports[1].instance = cdc;
    EXAMPLE_LOG_INFO(TAG, "CDC Port 1 activated (if 2/3)");
}

static void cdc1_deactivate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    g_ports[1].instance = UX_NULL;
    EXAMPLE_LOG_INFO(TAG, "CDC Port 1 deactivated");
}

/** @brief 通用单路 CDC 端口回显循环，由 port0 与 port1 各自线程并发执行。 */
static void run_port_echo_loop(UINT port_id)
{
    UCHAR *buf = g_port_buf[port_id];

    for (;;)
    {
        UX_SLAVE_CLASS_CDC_ACM *cdc = g_ports[port_id].instance;
        if (cdc == UX_NULL)
        {
            tx_thread_sleep(example_ms_to_ticks(50u));
            continue;
        }

        /* 两个端口都按当前速率逐包回显，不依赖空闲中断结束整包接收。 */
        ULONG packet_size = (_ux_system_slave->ux_system_slave_speed == UX_HIGH_SPEED_DEVICE)
                                ? DUAL_CDC_HS_MPS
                                : DUAL_CDC_FS_MPS;
        ULONG actual = 0u;
        UINT status = ux_device_class_cdc_acm_read(cdc, buf, packet_size, &actual);
        if ((status == UX_SUCCESS || status == UX_TRANSFER_TIMEOUT) && actual > 0u)
        {
            ULONG sent = 0u;
            if (ux_device_class_cdc_acm_write(cdc, buf, actual, &sent) == UX_SUCCESS)
            {
                g_ports[port_id].bytes_echoed += sent;
                example_platform_heartbeat(g_ports[0].bytes_echoed + g_ports[1].bytes_echoed);
            }
        }
        else if (status != UX_TRANSFER_TIMEOUT)
        {
            tx_thread_sleep(example_ms_to_ticks(5u));
        }
    }
}

/** @brief Port 0 线程：负责初始化 USBX 协议栈、注册两路 CDC ACM 类并拉起 DCD。 */
static void port0_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    static UX_SLAVE_CLASS_CDC_ACM_PARAMETER cdc0_param = {
        .ux_slave_class_cdc_acm_instance_activate = cdc0_activate,
        .ux_slave_class_cdc_acm_instance_deactivate = cdc0_deactivate,
        .ux_slave_class_cdc_acm_parameter_change = UX_NULL,
    };

    static UX_SLAVE_CLASS_CDC_ACM_PARAMETER cdc1_param = {
        .ux_slave_class_cdc_acm_instance_activate = cdc1_activate,
        .ux_slave_class_cdc_acm_instance_deactivate = cdc1_deactivate,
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

    EXAMPLE_CHECK(ux_example_stack_start(&cfg));
    EXAMPLE_CHECK(ux_device_stack_class_register(
        _ux_system_slave_class_cdc_acm_name, ux_device_class_cdc_acm_entry, 1u, 0u, &cdc0_param));
    EXAMPLE_CHECK(ux_device_stack_class_register(
        _ux_system_slave_class_cdc_acm_name, ux_device_class_cdc_acm_entry, 1u, 2u, &cdc1_param));
    EXAMPLE_CHECK(ux_example_dcd_start(40u));
    EXAMPLE_LOG_INFO(TAG, "USBX Dual CDC ACM ready (COM0=if0/1, COM1=if2/3)");

    run_port_echo_loop(0u);
}

/** @brief Port 1 线程：独立并行服务第二路虚拟串口回显。 */
static void port1_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    run_port_echo_loop(1u);
}

UINT example_init(void)
{
    UINT status = tx_thread_create(&g_port0_thread, "cdc_p0", port0_thread_entry, 0u, g_port0_stack,
                                   sizeof(g_port0_stack), UX_EX_RX_PRIORITY, UX_EX_CTRL_PRIORITY,
                                   TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    return tx_thread_create(&g_port1_thread, "cdc_p1", port1_thread_entry, 0u, g_port1_stack,
                            sizeof(g_port1_stack), UX_EX_TX_PRIORITY, UX_EX_CTRL_PRIORITY,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
