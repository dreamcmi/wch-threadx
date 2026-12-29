/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief CH32H417 双核 AMP 示例：V3F 与 V5F 独立运行 ThreadX，经 IPC/HSEM 握手协作，
 *        同时兼容纯 M 态与 M/U 混合态构建。
 */
#include "tx_example_common.h"
#include "platform.h"
#ifdef WCH_USER_MODE
#include "wch_user.h"
#endif

#ifdef Core_V3F
#define AMP_CORE_TAG "TX_AMP_V3F"
#else
#define AMP_CORE_TAG "TX_AMP_V5F"
#endif

#ifdef WCH_USER_MODE

/* M/U 混合态模式：U 态定时上报计数，M 态推进 IPC/HSEM 握手并打印日志。 */
static TX_QUEUE g_amp_queue;
static ULONG g_amp_storage[4];
static TX_THREAD g_user_thread;
static TX_THREAD g_amp_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_user_kernel_stack[2048];
static EXAMPLE_STACK_ALIGN UCHAR g_amp_stack[2048];
static WCH_USER_DATA UCHAR g_user_stack[1024];

enum
{
    HANDLE_AMP_SEND = 0u
};

static const wch_user_grant g_amp_grants[] = {
    [HANDLE_AMP_SEND] = {WCH_U_QUEUE_SEND, &g_amp_queue},
};

/** @brief U 态节拍生产线程：每 10 ms 经 ECALL 向 M 态队列投递递增计数。
 *  @param count 初始计数。
 */
static WCH_USER_CODE void user_amp_producer(ULONG count)
{
    const ULONG step_ticks = TX_TIMER_TICKS_PER_SECOND / 100u;
    for (;;)
    {
        if (wch_u_sleep(step_ticks) != TX_SUCCESS)
        {
            return;
        }
        ++count;
        if (wch_u_queue_send(HANDLE_AMP_SEND, &count, TX_WAIT_FOREVER) != TX_SUCCESS)
        {
            return;
        }
    }
}

static const wch_user_config g_user_amp_cfg = {
    user_amp_producer,    0u,           g_user_stack,
    sizeof(g_user_stack), g_amp_grants, (UINT)EXAMPLE_ARRAY_SIZE(g_amp_grants),
};

/** @brief M 态 AMP 协调线程：每次收到 U 态消息推进一次 amp_poll()，每秒输出双核进度。
 *  @param thread_input 线程参数（未使用）。
 */
static void amp_coord_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG count = 0u;

    EXAMPLE_LOG_INFO(AMP_CORE_TAG, "dual-core AMP started (mode=M/U)");
    for (;;)
    {
        /* 即便 U 态线程退出或发生故障，M 态线程仍须继续推进握手，防止对端误判超时。 */
        UINT status = tx_queue_receive(&g_amp_queue, &count, TX_TIMER_TICKS_PER_SECOND);
        if (status == TX_QUEUE_EMPTY)
        {
            ULONG peer = amp_poll();
            EXAMPLE_LOG_WARN(AMP_CORE_TAG, "user producer silent peer=%lu fault=0x%08lX", peer,
                             (ULONG)wch_user_fault.cause);
            continue;
        }
        EXAMPLE_CHECK(status);

        ULONG peer = amp_poll();
        if (count % 100u == 0u)
        {
            ULONG sec = count / 100u;
            example_count = sec;
            EXAMPLE_LOG_INFO(AMP_CORE_TAG, "sec=%lu peer=%lu faults=%lu tick=%lu", sec, peer,
                             (ULONG)wch_user_fault.count, tx_time_get());
        }
    }
}

/** @brief M/U 混合态 AMP 初始化：创建队列、U 态生产线程与 M 态握手线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(
        tx_queue_create(&g_amp_queue, "amp_q", TX_1_ULONG, g_amp_storage, sizeof(g_amp_storage)));
    EXAMPLE_CHECK(tx_thread_create(&g_amp_thread, "amp_m", amp_coord_entry, 0u, g_amp_stack,
                                   sizeof(g_amp_stack), TX_EX_PRIO_HIGH, TX_EX_PRIO_HIGH,
                                   TX_NO_TIME_SLICE, TX_AUTO_START));
    return wch_user_thread_create(&g_user_thread, "amp_u", &g_user_amp_cfg, g_user_kernel_stack,
                                  sizeof(g_user_kernel_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                                  TX_NO_TIME_SLICE, TX_AUTO_START);
}

#else

/* 纯 M 态模式：每 10 ms 推进一次 IPC/HSEM 核间握手，每秒打印本核轮次与对端确认序号。 */
static TX_THREAD g_amp_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_amp_stack[2048];

/** @brief 纯 M 态 AMP 握手线程。
 *  @param thread_input 初始计数。
 */
static void amp_worker_entry(ULONG thread_input)
{
    const ULONG poll_ticks = TX_TIMER_TICKS_PER_SECOND / 100u;
    ULONG sec = thread_input;

    EXAMPLE_LOG_INFO(AMP_CORE_TAG, "dual-core AMP started (mode=M-only)");
    for (;;)
    {
        ULONG peer = 0u;
        for (UINT i = 0u; i < 100u; ++i)
        {
            EXAMPLE_CHECK(tx_thread_sleep(poll_ticks));
            peer = amp_poll();
        }
        ++sec;
        example_count = sec;
        EXAMPLE_LOG_INFO(AMP_CORE_TAG, "sec=%lu peer=%lu tick=%lu", sec, peer, tx_time_get());
    }
}

/** @brief 纯 M 态 AMP 初始化：创建核间握手工作线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    return tx_thread_create(&g_amp_thread, "amp_worker", amp_worker_entry, 0u, g_amp_stack,
                            sizeof(g_amp_stack), TX_EX_PRIO_HIGH, TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}

#endif
