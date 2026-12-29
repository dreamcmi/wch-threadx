/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 运行信息查询示例：实时读取线程、队列、信号量与字节池的运行期元数据。
 */
#include "tx_example_common.h"

#define TAG "TX_RTINFO"

static TX_THREAD g_worker_thread;
static TX_THREAD g_monitor_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_monitor_stack[TX_EX_STACK_MEDIUM];

static TX_QUEUE g_work_queue;
static ULONG g_work_queue_buf[8];
static TX_SEMAPHORE g_work_sem;
static TX_BYTE_POOL g_work_pool;
static _Alignas(8) UCHAR g_work_pool_mem[512];

/** @brief 工作线程：定期分配并释放字节池块、投递队列消息并操作信号量，制造可观测状态变化。
 *  @param thread_input 线程参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG seq = 0u;

    for (;;)
    {
        ++seq;
        VOID *blk_a = TX_NULL;
        VOID *blk_b = TX_NULL;
        EXAMPLE_CHECK(tx_byte_allocate(&g_work_pool, &blk_a, 64u, TX_WAIT_FOREVER));
        EXAMPLE_CHECK(tx_byte_allocate(&g_work_pool, &blk_b, 96u, TX_WAIT_FOREVER));

        /* 保持队列中有 1~4 条待处理消息，便于监控线程观察 enqueued / available 变化。 */
        ULONG msg = seq;
        if (tx_queue_send(&g_work_queue, &msg, TX_NO_WAIT) == TX_QUEUE_FULL)
        {
            ULONG dropped = 0u;
            (void)tx_queue_receive(&g_work_queue, &dropped, TX_NO_WAIT);
            EXAMPLE_CHECK(tx_queue_send(&g_work_queue, &msg, TX_NO_WAIT));
        }

        EXAMPLE_CHECK(tx_semaphore_put(&g_work_sem));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(120u)));

        /* 交替释放与保留，让监控线程能看到可用字节与碎片变化。 */
        EXAMPLE_CHECK(tx_byte_release(blk_a));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(80u)));
        EXAMPLE_CHECK(tx_byte_release(blk_b));
        (void)tx_semaphore_get(&g_work_sem, TX_NO_WAIT);
    }
}

/** @brief 监控线程：调用四类 *_info_get API 采集并打印内核对象快照。
 *  @param thread_input 线程参数（未使用）。
 */
static void monitor_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "runtime info inspector started");
    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(400u)));
        ++round;

        TX_NAME_CONST CHAR *t_name = TX_NULL;
        UINT t_state = 0u;
        ULONG t_runs = 0u;
        UINT t_prio = 0u;
        UINT t_thresh = 0u;
        ULONG t_slice = 0u;
        EXAMPLE_CHECK(tx_thread_info_get(&g_worker_thread, &t_name, &t_state, &t_runs, &t_prio,
                                         &t_thresh, &t_slice, TX_NULL, TX_NULL));

        TX_NAME_CONST CHAR *q_name = TX_NULL;
        ULONG q_enq = 0u;
        ULONG q_avail = 0u;
        ULONG q_susp = 0u;
        EXAMPLE_CHECK(
            tx_queue_info_get(&g_work_queue, &q_name, &q_enq, &q_avail, TX_NULL, &q_susp, TX_NULL));

        TX_NAME_CONST CHAR *s_name = TX_NULL;
        ULONG s_val = 0u;
        ULONG s_susp = 0u;
        EXAMPLE_CHECK(
            tx_semaphore_info_get(&g_work_sem, &s_name, &s_val, TX_NULL, &s_susp, TX_NULL));

        TX_NAME_CONST CHAR *p_name = TX_NULL;
        ULONG p_avail = 0u;
        ULONG p_frags = 0u;
        ULONG p_susp = 0u;
        EXAMPLE_CHECK(tx_byte_pool_info_get(&g_work_pool, &p_name, &p_avail, &p_frags, TX_NULL,
                                            &p_susp, TX_NULL));

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "=== snapshot #%lu ===", round);
        EXAMPLE_LOG_INFO(TAG, "  thread[%s]: state=%s runs=%lu prio=%u thresh=%u slice=%lu",
                         t_name ? t_name : "?", tx_example_thread_state_str(t_state), t_runs,
                         t_prio, t_thresh, t_slice);
        EXAMPLE_LOG_INFO(TAG, "  queue[%s]:  enq=%lu avail=%lu susp=%lu", q_name ? q_name : "?",
                         q_enq, q_avail, q_susp);
        EXAMPLE_LOG_INFO(TAG, "  sem[%s]:    count=%lu susp=%lu", s_name ? s_name : "?", s_val,
                         s_susp);
        EXAMPLE_LOG_INFO(TAG, "  pool[%s]:   avail=%lu B frags=%lu susp=%lu", p_name ? p_name : "?",
                         p_avail, p_frags, p_susp);
    }
}

/** @brief 创建队列、信号量、字节池及工作/监控线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(tx_queue_create(&g_work_queue, "work_q", TX_1_ULONG, g_work_queue_buf,
                                  sizeof(g_work_queue_buf)));
    EXAMPLE_CHECK(tx_semaphore_create(&g_work_sem, "work_sem", 0u));
    EXAMPLE_CHECK(
        tx_byte_pool_create(&g_work_pool, "work_pool", g_work_pool_mem, sizeof(g_work_pool_mem)));

    EXAMPLE_CHECK(tx_thread_create(&g_worker_thread, "worker", worker_thread_entry, 0u,
                                   g_worker_stack, sizeof(g_worker_stack), TX_EX_PRIO_MEDIUM,
                                   TX_EX_PRIO_MEDIUM, 10u, TX_AUTO_START));
    return tx_thread_create(&g_monitor_thread, "monitor", monitor_thread_entry, 0u, g_monitor_stack,
                            sizeof(g_monitor_stack), TX_EX_PRIO_LOW, TX_EX_PRIO_LOW,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
