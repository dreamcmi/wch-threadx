/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 内核性能统计示例：调用线程、信号量、队列、互斥量与定时器的单对象及全局性能统计
 * API。
 */
#include "tx_example_common.h"

#define TAG "TX_KSTATS"

static TX_THREAD g_prod_thread;
static TX_THREAD g_cons_thread;
static TX_THREAD g_report_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_prod_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_cons_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_report_stack[TX_EX_STACK_MEDIUM];

static TX_SEMAPHORE g_sync_sem;
static TX_QUEUE g_data_queue;
static ULONG g_data_queue_buf[4];
static TX_MUTEX g_shared_mutex;
static TX_TIMER g_pulse_timer;

static volatile ULONG g_shared_counter = 0u;
static volatile ULONG g_timer_pulses = 0u;

/** @brief 周期软件定时器回调：制造定时器到期性能计数。
 *  @param input 定时器参数（未使用）。
 */
static void pulse_timer_callback(ULONG input)
{
    EXAMPLE_UNUSED(input);
    ++g_timer_pulses;
}

/** @brief 生产者线程：持有互斥量更新共享计数、发送队列消息并释放信号量。
 *  @param thread_input 线程参数（未使用）。
 */
static void prod_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG seq = 0u;

    for (;;)
    {
        ++seq;
        EXAMPLE_CHECK(tx_mutex_get(&g_shared_mutex, TX_WAIT_FOREVER));
        g_shared_counter += 1u;
        /* 短暂让出 CPU，使低/高优先级线程产生可控竞争统计。 */
        tx_thread_relinquish();
        EXAMPLE_CHECK(tx_mutex_put(&g_shared_mutex));

        EXAMPLE_CHECK(tx_queue_send(&g_data_queue, &seq, TX_WAIT_FOREVER));
        EXAMPLE_CHECK(tx_semaphore_put(&g_sync_sem));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(40u)));
    }
}

/** @brief 消费者线程：阻塞等待信号量、接收队列消息并在互斥量保护下校验。
 *  @param thread_input 线程参数（未使用）。
 */
static void cons_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_sync_sem, TX_WAIT_FOREVER));
        ULONG msg = 0u;
        EXAMPLE_CHECK(tx_queue_receive(&g_data_queue, &msg, TX_WAIT_FOREVER));

        EXAMPLE_CHECK(tx_mutex_get(&g_shared_mutex, TX_WAIT_FOREVER));
        g_shared_counter += (msg & 1u);
        EXAMPLE_CHECK(tx_mutex_put(&g_shared_mutex));
    }
}

/** @brief 统计汇报线程：定期读取各内核对象单对象及系统级性能计数并输出。
 *  @param thread_input 线程参数（未使用）。
 */
static void report_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "kernel performance stats reporter started");
    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(600u)));
        ++round;

        /* 1. 线程单对象与系统级统计 */
        ULONG t_res = 0u, t_susp = 0u, t_sol = 0u, t_irq = 0u, t_rel = 0u;
        ULONG sys_res = 0u, sys_susp = 0u, sys_idle = 0u, sys_non_idle = 0u;
        EXAMPLE_CHECK(tx_thread_performance_info_get(&g_prod_thread, &t_res, &t_susp, &t_sol,
                                                     &t_irq, TX_NULL, TX_NULL, &t_rel, TX_NULL,
                                                     TX_NULL, TX_NULL));
        EXAMPLE_CHECK(tx_thread_performance_system_info_get(&sys_res, &sys_susp, TX_NULL, TX_NULL,
                                                            TX_NULL, TX_NULL, TX_NULL, TX_NULL,
                                                            TX_NULL, &sys_non_idle, &sys_idle));

        /* 2. 信号量性能统计 */
        ULONG s_puts = 0u, s_gets = 0u, s_susp = 0u, s_tmo = 0u;
        EXAMPLE_CHECK(
            tx_semaphore_performance_info_get(&g_sync_sem, &s_puts, &s_gets, &s_susp, &s_tmo));

        /* 3. 队列性能统计 */
        ULONG q_sent = 0u, q_recv = 0u, q_empty_s = 0u, q_full_s = 0u;
        EXAMPLE_CHECK(tx_queue_performance_info_get(&g_data_queue, &q_sent, &q_recv, &q_empty_s,
                                                    &q_full_s, TX_NULL, TX_NULL));

        /* 4. 互斥量性能统计 */
        ULONG m_puts = 0u, m_gets = 0u, m_susp = 0u, m_inv = 0u, m_inh = 0u;
        EXAMPLE_CHECK(tx_mutex_performance_info_get(&g_shared_mutex, &m_puts, &m_gets, &m_susp,
                                                    TX_NULL, &m_inv, &m_inh));

        /* 5. 软件定时器性能统计 */
        ULONG tm_act = 0u, tm_react = 0u, tm_deact = 0u, tm_exp = 0u;
        EXAMPLE_CHECK(tx_timer_performance_info_get(&g_pulse_timer, &tm_act, &tm_react, &tm_deact,
                                                    &tm_exp, TX_NULL));

        EXAMPLE_ASSERT(s_puts > 0u && q_sent > 0u && m_gets > 0u && tm_exp > 0u);
        example_platform_heartbeat(round);

        EXAMPLE_LOG_INFO(TAG, "=== kernel stats #%lu (shared=%lu) ===", round, g_shared_counter);
        EXAMPLE_LOG_INFO(TAG, "  thread[prod]: res=%lu susp=%lu sol_pre=%lu irq_pre=%lu rel=%lu",
                         t_res, t_susp, t_sol, t_irq, t_rel);
        EXAMPLE_LOG_INFO(TAG, "  thread[sys]:  res=%lu susp=%lu idle_ret=%lu non_idle=%lu", sys_res,
                         sys_susp, sys_idle, sys_non_idle);
        EXAMPLE_LOG_INFO(TAG, "  sem[sync]:    puts=%lu gets=%lu susp=%lu tmo=%lu", s_puts, s_gets,
                         s_susp, s_tmo);
        EXAMPLE_LOG_INFO(TAG, "  queue[data]:  sent=%lu recv=%lu empty_s=%lu full_s=%lu", q_sent,
                         q_recv, q_empty_s, q_full_s);
        EXAMPLE_LOG_INFO(TAG, "  mutex[shrd]:  gets=%lu puts=%lu susp=%lu inv=%lu inh=%lu", m_gets,
                         m_puts, m_susp, m_inv, m_inh);
        EXAMPLE_LOG_INFO(TAG, "  timer[pulse]: act=%lu react=%lu deact=%lu exp=%lu", tm_act,
                         tm_react, tm_deact, tm_exp);
    }
}

/** @brief 创建信号量、队列、互斥量、定时器及三类工作/统计线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    const ULONG timer_ticks = example_ms_to_ticks(50u);

    EXAMPLE_CHECK(tx_semaphore_create(&g_sync_sem, "sync_sem", 0u));
    EXAMPLE_CHECK(tx_queue_create(&g_data_queue, "data_q", TX_1_ULONG, g_data_queue_buf,
                                  sizeof(g_data_queue_buf)));
    EXAMPLE_CHECK(tx_mutex_create(&g_shared_mutex, "shared_mtx", TX_INHERIT));
    EXAMPLE_CHECK(tx_timer_create(&g_pulse_timer, "pulse_tmr", pulse_timer_callback, 0u,
                                  timer_ticks, timer_ticks, TX_AUTO_ACTIVATE));

    EXAMPLE_CHECK(tx_thread_create(&g_cons_thread, "cons", cons_thread_entry, 0u, g_cons_stack,
                                   sizeof(g_cons_stack), TX_EX_PRIO_HIGH, TX_EX_PRIO_HIGH,
                                   TX_NO_TIME_SLICE, TX_AUTO_START));
    EXAMPLE_CHECK(tx_thread_create(&g_prod_thread, "prod", prod_thread_entry, 0u, g_prod_stack,
                                   sizeof(g_prod_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                                   TX_NO_TIME_SLICE, TX_AUTO_START));
    return tx_thread_create(&g_report_thread, "reporter", report_thread_entry, 0u, g_report_stack,
                            sizeof(g_report_stack), TX_EX_PRIO_LOW, TX_EX_PRIO_LOW,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
