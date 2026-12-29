/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief CH32H417、CH32X315、CH32V317 和 CH585M 的 USBX CDC ACM 双线程回显。
 * @details 保留原仓高速/全速实板回显语义：
 *          - 两个应用线程（接收/发送）按循环顺序交接 DMA 对齐缓冲块，实现收发并行；
 *          - 线程抢占阈值设为 UX_EX_CTRL_PRIORITY（3），防止查找端点与提交传输之间被控制线程拆除；
 *          - 断开重连时递增连接代号，丢弃旧会话已排队但尚未写回的数据块。
 */
#include "ux_example_common.h"
#include "ux_device_class_cdc_acm.h"

#define TAG "UX_CDC_ECHO"

enum
{
    CDC_EP_OUT = 0x01u,
    CDC_EP_IN = 0x82u,
    CDC_EP_NOTIFY = 0x83u,
    CDC_CONFIG_TOTAL_LEN = 75u,
/* 芯片间仅调整 SRAM 预算和收包间隔，收发线程及连续回显的 ZLP 规则共用。 */
#if defined(WCH_USBX_H417) && defined(WCH_USBX_HS)
    CDC_BLOCKS = 2u,
    CDC_BLOCK_SIZE = 8192u,
    CDC_POOL_SIZE = 16384u,
#elif defined(WCH_USBX_H417)
    CDC_BLOCKS = 4u,
    CDC_BLOCK_SIZE = 1024u,
    CDC_POOL_SIZE = 8192u,
#elif defined(WCH_USBX_FS)
    CDC_BLOCKS = 3u,
    CDC_BLOCK_SIZE = 1024u,
    CDC_POOL_SIZE = 2560u,
#elif defined(WCH_USBX_CH585)
    CDC_BLOCKS = 2u,
#ifdef WCH_USBX_CDC_STREAM
    CDC_BLOCK_SIZE = 24u * 1024u,
#else
    CDC_BLOCK_SIZE = 8192u,
#endif
    CDC_POOL_SIZE = 4096u,
#elif defined(WCH_USBX_CDC_STREAM)
    CDC_BLOCKS = 2u,
    CDC_BLOCK_SIZE = 21u * 512u,
    CDC_POOL_SIZE = 3072u,
#else
    CDC_BLOCKS = 2u,
    CDC_BLOCK_SIZE = 4096u,
    CDC_POOL_SIZE = 3072u,
#endif
/* CH585M 普通回显在 40 µs 后检查整包。连续传输延长检查间隔，减少长块被提前交付。
 * 全速口的空闲时间由各芯片的 USBFS 计时器单独设置。 */
#if (defined(WCH_USBX_CH585) || defined(WCH_USBX_X315)) && defined(WCH_USBX_CDC_STREAM)
    CDC_RX_GAP_US = 80u
#elif defined(WCH_USBX_X315)
    CDC_RX_GAP_US = 128u
#else
    CDC_RX_GAP_US = 40u
#endif
};

_Static_assert((CDC_BLOCK_SIZE % UX_EX_BULK_MPS) == 0u,
               "CDC OUT block size must be a multiple of endpoint max packet size");

/* clang-format off */
#define CDC_ACM_CONFIG_DESC(bulk_mps, int_interval)                                                \
    UX_EX_CONFIG_DESC(CDC_CONFIG_TOTAL_LEN, 2u, 1u, 0u, 0x80u, 50u),                               \
    UX_EX_IAD_DESC(0u, 2u, 0x02u, 0x02u, 0x01u, 0u),                                               \
    UX_EX_INTERFACE_DESC(0u, 0u, 1u, 0x02u, 0x02u, 0x01u, 0u),                                     \
    UX_EX_CDC_FUNC_DESCS(0u, 1u),                                                                  \
    UX_EX_ENDPOINT_DESC(CDC_EP_NOTIFY, UX_INTERRUPT_ENDPOINT, 16u, (int_interval)),                \
    UX_EX_INTERFACE_DESC(1u, 0u, 2u, 0x0Au, 0x00u, 0x00u, 0u),                                     \
    UX_EX_ENDPOINT_DESC(CDC_EP_OUT, UX_BULK_ENDPOINT, (bulk_mps), 0u),                             \
    UX_EX_ENDPOINT_DESC(CDC_EP_IN, UX_BULK_ENDPOINT, (bulk_mps), 0u)

#ifdef WCH_USBX_FS
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0x02u, 0x02u, 0x00u, UX_EX_VID_WCH, 0xFE0Cu, 0x0102u, 1u, 2u, 3u, 1u),
    CDC_ACM_CONFIG_DESC(64u, 16u),
};
#else
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0x02u, 0x02u, 0x00u, UX_EX_VID_WCH, 0xFE0Cu, 0x0200u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0x02u, 0x02u, 0x00u, 1u),
    CDC_ACM_CONFIG_DESC(64u, 16u),
};

static UCHAR g_hs_framework[] = {
    UX_EX_DEVICE_DESC(0x02u, 0x02u, 0x00u, UX_EX_VID_WCH, 0xFE0Cu, 0x0200u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0x02u, 0x02u, 0x00u, 1u),
    CDC_ACM_CONFIG_DESC(512u, 8u),
};
#endif

static UCHAR g_string_framework[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x11" "WCH USBX CDC Echo"
#if defined(WCH_USBX_CH585) && defined(WCH_USBX_FS)
    "\x09\x04\x03\x0a" "WCH585FS01";
#elif defined(WCH_USBX_CH585)
    "\x09\x04\x03\x0a" "WCH585HS01";
#else
    "\x09\x04\x03\x0a" "WCHCDC0100";
#endif
/* clang-format on */

typedef struct
{
    _Alignas(4) UCHAR data[CDC_BLOCK_SIZE];
    ULONG length;
    ULONG session;
} cdc_echo_block_t;

static UX_EX_POOL_ATTR UCHAR g_ux_pool[CDC_POOL_SIZE];
static UX_EX_DMA_ALIGN cdc_echo_block_t g_blocks[CDC_BLOCKS];

static UX_SLAVE_CLASS_CDC_ACM *volatile g_cdc_acm;
static volatile UINT g_active;
static volatile ULONG g_generation;
static ULONG g_total_echoed;

static TX_SEMAPHORE g_connected_sem;
static TX_SEMAPHORE g_free_blocks;
static TX_SEMAPHORE g_ready_blocks;
static TX_THREAD g_rx_thread;
static TX_THREAD g_tx_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_rx_stack[UX_EX_STACK_MEDIUM];
static EXAMPLE_STACK_ALIGN UCHAR g_tx_stack[UX_EX_STACK_MEDIUM];

/** @brief CDC ACM 类激活回调：配置读超时、发布类句柄并唤醒接收线程。
 *  @param instance USBX 创建的 UX_SLAVE_CLASS_CDC_ACM 实例指针。
 */
static void cdc_instance_activate(VOID *instance)
{
    UX_SLAVE_CLASS_CDC_ACM *cdc = (UX_SLAVE_CLASS_CDC_ACM *)instance;
    EXAMPLE_CHECK(ux_device_class_cdc_acm_ioctl(cdc, UX_SLAVE_CLASS_CDC_ACM_IOCTL_SET_READ_TIMEOUT,
                                                (VOID *)(uintptr_t)UX_EX_READ_TIMEOUT));
    g_cdc_acm = cdc;
    g_active = 1u;
    ux_example_state_notify(UX_DEVICE_CONFIGURED);
    (void)tx_semaphore_ceiling_put(&g_connected_sem, 1u);
    EXAMPLE_LOG_INFO(TAG, "CDC ACM activated (session=%lu)", g_generation);
}

/** @brief CDC ACM 类撤销回调：递增连接代号使旧块失效，阻止新请求访问已拆除端点。
 *  @param instance 即将撤销的 CDC ACM 实例指针。
 */
static void cdc_instance_deactivate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    if (g_active)
    {
        g_active = 0u;
        ++g_generation;
    }
    g_cdc_acm = UX_NULL;
    EXAMPLE_LOG_INFO(TAG, "CDC ACM deactivated (next session=%lu)", g_generation);
}

/** @brief 主机修改串口波特率或 DTR/RTS 控制线状态时的通知回调。
 *  @param instance 当前 CDC ACM 实例指针。
 */
static void cdc_parameter_change(VOID *instance)
{
    UX_SLAVE_CLASS_CDC_ACM *cdc = (UX_SLAVE_CLASS_CDC_ACM *)instance;
    UX_SLAVE_CLASS_CDC_ACM_LINE_CODING_PARAMETER coding;
    UX_SLAVE_CLASS_CDC_ACM_LINE_STATE_PARAMETER state;

    if (ux_device_class_cdc_acm_ioctl(cdc, UX_SLAVE_CLASS_CDC_ACM_IOCTL_GET_LINE_CODING, &coding) ==
            UX_SUCCESS &&
        ux_device_class_cdc_acm_ioctl(cdc, UX_SLAVE_CLASS_CDC_ACM_IOCTL_GET_LINE_STATE, &state) ==
            UX_SUCCESS)
    {
        EXAMPLE_LOG_INFO(TAG, "line coding: %lu baud %u-%u-%u dtr=%u rts=%u",
                         coding.ux_slave_class_cdc_acm_parameter_baudrate,
                         (UINT)coding.ux_slave_class_cdc_acm_parameter_data_bit,
                         (UINT)coding.ux_slave_class_cdc_acm_parameter_parity,
                         (UINT)coding.ux_slave_class_cdc_acm_parameter_stop_bit,
                         (UINT)state.ux_slave_class_cdc_acm_parameter_dtr,
                         (UINT)state.ux_slave_class_cdc_acm_parameter_rts);
    }
}

/** @brief 等待主机枚举并激活 CDC ACM 类，返回当前会话代号。 */
static ULONG wait_cdc_ready(void)
{
    while (!g_active || g_cdc_acm == UX_NULL)
    {
        /* 主机可随时接入。激活通知可能来自已撤销的会话，唤醒后重新核对类句柄。 */
        EXAMPLE_CHECK(tx_semaphore_get(&g_connected_sem, TX_WAIT_FOREVER));
    }
    return g_generation;
}

/** @brief 等待一帧非空主机数据；读超时时若已有完整包仍按实际长度交付。 */
static void receive_block(cdc_echo_block_t *block)
{
    for (;;)
    {
        block->session = wait_cdc_ready();
        block->length = 0u;
        UX_SLAVE_CLASS_CDC_ACM *cdc = g_cdc_acm;
        if (cdc == UX_NULL)
        {
            tx_thread_sleep(1u);
            continue;
        }
        UINT status =
            ux_device_class_cdc_acm_read(cdc, block->data, sizeof(block->data), &block->length);
        if (status != UX_SUCCESS && status != UX_TRANSFER_TIMEOUT)
        {
            tx_thread_sleep(1u);
            continue;
        }
        /* 节拍超时也可能已收整包。只交付实际数据，空闲超时和单独的 ZLP 继续读。 */
        if (block->length > 0u)
        {
            return;
        }
    }
}

/** @brief 接收线程入口：在线程上下文启动 USBX 协议栈、注册 CDC ACM 类并拉起 DCD。
 *  @param thread_input 线程参数（未使用）。
 */
static void rx_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    static UX_SLAVE_CLASS_CDC_ACM_PARAMETER cdc_param = {
        .ux_slave_class_cdc_acm_instance_activate = cdc_instance_activate,
        .ux_slave_class_cdc_acm_instance_deactivate = cdc_instance_deactivate,
        .ux_slave_class_cdc_acm_parameter_change = cdc_parameter_change,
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
        _ux_system_slave_class_cdc_acm_name, ux_device_class_cdc_acm_entry, 1u, 0u, &cdc_param));
    EXAMPLE_CHECK(ux_example_dcd_start(CDC_RX_GAP_US));
    EXAMPLE_LOG_INFO(TAG, "USBX CDC ACM Echo ready (block=%u x %u)", CDC_BLOCK_SIZE, CDC_BLOCKS);

    for (UINT idx = 0u;; idx = (idx + 1u) % CDC_BLOCKS)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_free_blocks, TX_WAIT_FOREVER));
        receive_block(&g_blocks[idx]);
        EXAMPLE_CHECK(tx_semaphore_put(&g_ready_blocks));
    }
}

#ifdef WCH_USBX_CDC_STREAM
/** @brief 在发送线程中接续下一块，或用 ZLP 结束整包结尾的读请求。
 *  @param cdc 上次写入的 CDC 实例，仅在连接代号仍有效时使用。
 *  @param session 写入时的连接代号。
 *  @param sent 成功写入的字节数。
 *  @return 已取得下一块的信号量时返回 1，否则返回 0。
 */
static UINT continue_stream(UX_SLAVE_CLASS_CDC_ACM *cdc, ULONG session, ULONG sent)
{
    if (!sent)
        return 0u;
    /* 满块可能还有后续数据。未满块已检测到空闲或收到短包，不再等节拍。 */
    if (sent == CDC_BLOCK_SIZE)
    {
        UINT status = tx_semaphore_get(&g_ready_blocks, 1u);
        if (status == TX_SUCCESS)
            return 1u;
        if (status != TX_NO_INSTANCE)
            EXAMPLE_CHECK(status);
    }
    ULONG mps = _ux_system_slave->ux_system_slave_speed == UX_HIGH_SPEED_DEVICE ? 512u : 64u;
    if (!(sent % mps) && g_active && g_generation == session && g_cdc_acm == cdc)
    {
        /* 数据块已归还，零长度写不再引用原缓冲。断开时由 USBX 取消在途写。 */
        ULONG actual;
        (void)ux_device_class_cdc_acm_write(cdc, UX_NULL, 0u, &actual);
    }
    return 0u;
}
#endif

/** @brief 发送线程入口：将收到的块按原顺序写回主机，并更新全局回显字节计数。
 *  @param thread_input 线程参数（未使用）。
 */
static void tx_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(tx_semaphore_get(&g_ready_blocks, TX_WAIT_FOREVER));
    for (UINT idx = 0u;; idx = (idx + 1u) % CDC_BLOCKS)
    {
        cdc_echo_block_t *block = &g_blocks[idx];
        ULONG session = block->session;
        UX_SLAVE_CLASS_CDC_ACM *cdc = g_cdc_acm;
        ULONG sent = 0u;

        if (g_active && g_generation == session && cdc != UX_NULL)
        {
            if (ux_device_class_cdc_acm_write(cdc, block->data, block->length, &sent) == UX_SUCCESS)
            {
                g_total_echoed += sent;
                example_platform_heartbeat(g_total_echoed);
            }
            else
                sent = 0u;
        }
        EXAMPLE_CHECK(tx_semaphore_put(&g_free_blocks));
#ifdef WCH_USBX_CDC_STREAM
        if (continue_stream(cdc, session, sent))
            continue;
#endif
        EXAMPLE_CHECK(tx_semaphore_get(&g_ready_blocks, TX_WAIT_FOREVER));
    }
}

/** @brief 示例统一入口：创建同步信号量与收发线程（不在此处阻塞启动 DCD）。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_semaphore_create(&g_connected_sem, "cdc_conn", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_free_blocks, "cdc_free", CDC_BLOCKS);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_ready_blocks, "cdc_ready", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_thread_create(&g_rx_thread, "cdc_rx", rx_thread_entry, 0u, g_rx_stack,
                              sizeof(g_rx_stack), UX_EX_RX_PRIORITY, UX_EX_CTRL_PRIORITY,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    return tx_thread_create(&g_tx_thread, "cdc_tx", tx_thread_entry, 0u, g_tx_stack,
                            sizeof(g_tx_stack), UX_EX_TX_PRIORITY, UX_EX_CTRL_PRIORITY,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
