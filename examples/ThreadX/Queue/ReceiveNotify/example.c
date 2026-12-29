/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 队列发送通知回调（tx_queue_send_notify）示例：单分发线程借助事件标志复用多条队列。
 */
#include "tx_example_common.h"

#define TAG "TX_Q_NOTIFY"

#define QUEUE_CAPACITY 4u
#define EVT_CMD_READY (1UL << 0)
#define EVT_DATA_READY (1UL << 1)
#define EVT_ANY_QUEUE (EVT_CMD_READY | EVT_DATA_READY)

static TX_QUEUE g_cmd_queue;
static TX_QUEUE g_data_queue;
static ULONG g_cmd_q_storage[QUEUE_CAPACITY];
static ULONG g_data_q_storage[QUEUE_CAPACITY];

static TX_EVENT_FLAGS_GROUP g_notify_events;

static TX_THREAD g_dispatcher_thread;
static TX_THREAD g_cmd_producer_thread;
static TX_THREAD g_data_producer_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_dispatcher_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_cmd_producer_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_data_producer_stack[TX_EX_STACK_SMALL];

/* 统计回调触发次数（可能由不同发送者或 ISR 上下文调用，标记为 volatile）。 */
static volatile ULONG g_cmd_notify_hits = 0u;
static volatile ULONG g_data_notify_hits = 0u;

/** @brief 队列发送到达通知回调：向统一事件标志组置位，唤醒多路分发线程。
 *  @param notify_queue_ptr 刚收到新消息的队列控制块指针。
 *  @details 本回调在发送者上下文（或 ISR）中被内核调用，严禁阻塞，仅允许调用非阻塞通知 API。
 */
static void queue_send_notify_cb(TX_QUEUE *notify_queue_ptr)
{
    if (notify_queue_ptr == &g_cmd_queue)
    {
        g_cmd_notify_hits++;
        (void)tx_event_flags_set(&g_notify_events, EVT_CMD_READY, TX_OR);
    }
    else if (notify_queue_ptr == &g_data_queue)
    {
        g_data_notify_hits++;
        (void)tx_event_flags_set(&g_notify_events, EVT_DATA_READY, TX_OR);
    }
}

/** @brief 控制命令生产者：每 550 ms 向高优先级命令队列发送一条命令码。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void cmd_producer_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG cmd_seq = 0u;

    for (;;)
    {
        ++cmd_seq;
        ULONG cmd = 0xC0000000UL | cmd_seq;
        EXAMPLE_CHECK(tx_queue_send(&g_cmd_queue, &cmd, TX_WAIT_FOREVER));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(550u)));
    }
}

/** @brief 业务数据生产者：每 220 ms 向数据队列发送一条采样值。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void data_producer_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG data_seq = 0u;

    for (;;)
    {
        ++data_seq;
        ULONG data = 0xD0000000UL | data_seq;
        EXAMPLE_CHECK(tx_queue_send(&g_data_queue, &data, TX_WAIT_FOREVER));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(220u)));
    }
}

/** @brief 单分发线程：阻塞在统一事件标志组上，按命令优先顺序非阻塞排空就绪队列。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void dispatcher_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG handled_total = 0u;

    EXAMPLE_LOG_INFO(TAG, "dispatcher waiting for queue send-notify events");
    for (;;)
    {
        ULONG flags = 0u;
        ULONG msg = 0u;

        /* 统一等待任意队列触发的到达事件，并原子清除已观察到的位。 */
        EXAMPLE_CHECK(tx_event_flags_get(&g_notify_events, EVT_ANY_QUEUE, TX_OR_CLEAR, &flags,
                                         TX_WAIT_FOREVER));

        /* 关键：事件位可能合并多次发送通知，因此唤醒后必须用 while + TX_NO_WAIT 彻底排空。 */
        if ((flags & EVT_CMD_READY) != 0u)
        {
            while (tx_queue_receive(&g_cmd_queue, &msg, TX_NO_WAIT) == TX_SUCCESS)
            {
                ++handled_total;
                example_platform_heartbeat(handled_total);
                EXAMPLE_LOG_INFO(TAG, "CMD  msg=0x%08lx notify_hits=%lu total=%lu", msg,
                                 g_cmd_notify_hits, handled_total);
            }
        }

        if ((flags & EVT_DATA_READY) != 0u)
        {
            while (tx_queue_receive(&g_data_queue, &msg, TX_NO_WAIT) == TX_SUCCESS)
            {
                ++handled_total;
                example_platform_heartbeat(handled_total);
                EXAMPLE_LOG_INFO(TAG, "DATA msg=0x%08lx notify_hits=%lu total=%lu", msg,
                                 g_data_notify_hits, handled_total);
            }
        }
    }
}

/** @brief 创建双队列、注册 tx_queue_send_notify() 回调并启动分发与生产线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_event_flags_create(&g_notify_events, "q_notify_ef");
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_queue_create(&g_cmd_queue, "cmd_queue", TX_1_ULONG, g_cmd_q_storage,
                             sizeof(g_cmd_q_storage));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_queue_create(&g_data_queue, "data_queue", TX_1_ULONG, g_data_q_storage,
                             sizeof(g_data_q_storage));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    /* 为两条队列注册同一个通知回调（须确保未定义 TX_DISABLE_NOTIFY_CALLBACKS）。 */
    status = tx_queue_send_notify(&g_cmd_queue, queue_send_notify_cb);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_queue_send_notify(&g_data_queue, queue_send_notify_cb);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_dispatcher_thread, "q_dispatch", dispatcher_thread_entry, 0u,
                              g_dispatcher_stack, sizeof(g_dispatcher_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_cmd_producer_thread, "q_cmd_prod", cmd_producer_entry, 0u,
                              g_cmd_producer_stack, sizeof(g_cmd_producer_stack), TX_EX_PRIO_MEDIUM,
                              TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_data_producer_thread, "q_data_prod", data_producer_entry, 0u,
                            g_data_producer_stack, sizeof(g_data_producer_stack), TX_EX_PRIO_LOW,
                            TX_EX_PRIO_LOW, TX_NO_TIME_SLICE, TX_AUTO_START);
}
