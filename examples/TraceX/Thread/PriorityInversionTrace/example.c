/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief TraceX 优先级反转与优先级继承对比分析示例：在追踪缓冲中对比 TX_NO_INHERIT 与 TX_INHERIT。
 */
#include "tracex_example_common.h"

#define TAG "TRX_PINV"

#define USER_EVT_PHASE_NO_INHERIT (TX_TRACE_USER_EVENT_START + 40u)
#define USER_EVT_PHASE_INHERIT (TX_TRACE_USER_EVENT_START + 41u)
#define USER_EVT_HIGH_ACQUIRED (TX_TRACE_USER_EVENT_START + 42u)

#if defined(WCH_RAM_KB) && (WCH_RAM_KB < 32)
#define PHASE_TRACE_BYTES TRACEX_EX_BUFFER_SIZE
#else
#define PHASE_TRACE_BYTES 8192u
#endif
static _Alignas(4) UCHAR g_trace_buffer[PHASE_TRACE_BYTES];

static TX_THREAD g_ctrl_thread;
static TX_THREAD g_high_thread;
static TX_THREAD g_med_thread;
static TX_THREAD g_low_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_ctrl_stack[TRACEX_EX_STACK_MEDIUM];
static EXAMPLE_STACK_ALIGN UCHAR g_high_stack[TRACEX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_med_stack[TRACEX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_low_stack[TRACEX_EX_STACK_SMALL];

static TX_MUTEX g_mtx_no_inherit;
static TX_MUTEX g_mtx_inherit;
static TX_MUTEX *volatile g_active_mutex = TX_NULL;

static TX_SEMAPHORE g_start_low_sem;
static TX_SEMAPHORE g_low_locked_sem;
static TX_SEMAPHORE g_start_high_sem;
static TX_SEMAPHORE g_start_med_sem;
static TX_SEMAPHORE g_phase_done_sem;

static volatile ULONG g_high_wait_us = 0u;
static volatile ULONG g_phase_id = 0u;

/** @brief 基于高精度硬件计数器忙等指定微秒，模拟不阻塞 CPU 负载以便触发真实抢占。
 *  @param delay_us 忙等微秒数。
 */
static void busy_wait_us(ULONG delay_us)
{
    ULONG start = example_platform_cycle_get();
    while (example_cycles_to_us(start, example_platform_cycle_get()) < delay_us)
    {
        __asm__ volatile("nop");
    }
}

/** @brief 低优先级线程：先持有互斥量，通知协调器释放高/中优先级线程，再完成临界区释放互斥量。
 *  @param thread_input 线程参数（未使用）。
 */
static void low_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_start_low_sem, TX_WAIT_FOREVER));
        TX_MUTEX *mtx = g_active_mutex;

        EXAMPLE_CHECK(tx_mutex_get(mtx, TX_WAIT_FOREVER));
        /* 通知最高优先级协调线程：低优先级已持有互斥量，可同时释放高/中优先级线程。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_low_locked_sem));

        /* 临界区工作 3 ms：无继承时会被中优先级线程抢占拖延；有继承时提升至高优先级直接跑完。 */
        busy_wait_us(3000u);

        EXAMPLE_CHECK(tx_mutex_put(mtx));
        EXAMPLE_CHECK(tx_semaphore_put(&g_phase_done_sem));
    }
}

/** @brief 中优先级 CPU 密集线程：不访问互斥量，仅消耗 8 ms CPU 制造经典优先级反转。
 *  @param thread_input 线程参数（未使用）。
 */
static void med_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_start_med_sem, TX_WAIT_FOREVER));
        busy_wait_us(8000u);
        EXAMPLE_CHECK(tx_semaphore_put(&g_phase_done_sem));
    }
}

/** @brief 高优先级线程：争抢低优先级所持有的互斥量，记录等待阻塞微秒数并打点。
 *  @param thread_input 线程参数（未使用）。
 */
static void high_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_start_high_sem, TX_WAIT_FOREVER));
        TX_MUTEX *mtx = g_active_mutex;

        ULONG t0 = example_platform_cycle_get();
        EXAMPLE_CHECK(tx_mutex_get(mtx, TX_WAIT_FOREVER));
        ULONG wait_us = example_cycles_to_us(t0, example_platform_cycle_get());
        g_high_wait_us = wait_us;
        EXAMPLE_CHECK(
            tx_trace_user_event_insert(USER_EVT_HIGH_ACQUIRED, g_phase_id, wait_us, 0u, 0u));

        EXAMPLE_CHECK(tx_mutex_put(mtx));
        EXAMPLE_CHECK(tx_semaphore_put(&g_phase_done_sem));
    }
}

/** @brief 执行单次反转/继承实验场景，返回高优先级线程阻塞等待互斥量的微秒数。 */
static ULONG run_one_phase(TX_MUTEX *mtx, ULONG marker_evt, ULONG phase_num)
{
    g_active_mutex = mtx;
    g_phase_id = phase_num;
    g_high_wait_us = 0u;

    EXAMPLE_CHECK(tx_trace_user_event_insert(marker_evt, phase_num, 0u, 0u, 0u));
    EXAMPLE_CHECK(tx_semaphore_put(&g_start_low_sem));
    EXAMPLE_CHECK(tx_semaphore_get(&g_low_locked_sem, TX_WAIT_FOREVER));

    /* 协调线程为最高优先级，连续释放高/中优先级后，在阻塞瞬间由高优先级先抢跑并卡在互斥量上。 */
    EXAMPLE_CHECK(tx_semaphore_put(&g_start_high_sem));
    EXAMPLE_CHECK(tx_semaphore_put(&g_start_med_sem));

    for (UINT i = 0u; i < 3u; ++i)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_phase_done_sem, TX_WAIT_FOREVER));
    }
    return g_high_wait_us;
}

/** @brief 核对冻结快照中的阶段起点、高优先级获锁标记和两次完整的加锁与解锁。
 *  @param mtx 本阶段使用的互斥量。
 *  @param marker_evt 阶段起点事件 ID。
 *  @param phase_num 起点和获锁事件中的阶段编号。
 */
static void verify_phase(const TX_MUTEX *mtx, ULONG marker_evt, ULONG phase_num)
{
    ULONG address = (ULONG)(uintptr_t)mtx;
    EXAMPLE_ASSERT(tracex_example_count_field(g_trace_buffer, sizeof(g_trace_buffer), marker_evt,
                                              1u, phase_num) == 1u);
    EXAMPLE_ASSERT(tracex_example_count_field(g_trace_buffer, sizeof(g_trace_buffer),
                                              USER_EVT_HIGH_ACQUIRED, 1u, phase_num) == 1u);
    EXAMPLE_ASSERT(tracex_example_count_field(g_trace_buffer, sizeof(g_trace_buffer),
                                              TX_TRACE_MUTEX_GET, 1u, address) == 2u);
    EXAMPLE_ASSERT(tracex_example_count_field(g_trace_buffer, sizeof(g_trace_buffer),
                                              TX_TRACE_MUTEX_PUT, 1u, address) == 2u);
}

/** @brief 协调线程：连续捕获无继承（反转）与开启继承两个阶段并比对阻塞时间。
 *  @param thread_input 线程参数（未使用）。
 */
static void ctrl_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "priority inversion vs inheritance trace demo started");
    for (;;)
    {
        ++round;

        UINT status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT);
        if (status == TX_NOT_DONE)
        {
            EXAMPLE_CHECK(tx_trace_disable());
            status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT);
        }
        EXAMPLE_CHECK(status);

#if defined(WCH_RAM_KB) && (WCH_RAM_KB < 32)
        /* 小容量单核保留互斥量和阶段打点，省去高频节拍、调度和同步信号量记录。 */
        EXAMPLE_CHECK(tx_trace_event_filter(TX_TRACE_INTERNAL_EVENTS | TX_TRACE_SEMAPHORE_EVENTS));
#endif
        ULONG wait_no_inh = run_one_phase(&g_mtx_no_inherit, USER_EVT_PHASE_NO_INHERIT, 0u);
        ULONG wait_inh = run_one_phase(&g_mtx_inherit, USER_EVT_PHASE_INHERIT, 1u);

        EXAMPLE_CHECK(tx_trace_disable());

        /* 开启优先级继承后，低优先级线程不被中优先级打断，高优先级等待时间显著缩短。 */
        EXAMPLE_ASSERT(wait_no_inh > wait_inh);
        verify_phase(&g_mtx_no_inherit, USER_EVT_PHASE_NO_INHERIT, 0u);
        verify_phase(&g_mtx_inherit, USER_EVT_PHASE_INHERIT, 1u);

        ULONG mtx_events =
            tracex_example_count_range(g_trace_buffer, sizeof(g_trace_buffer), 50u, 57u);
        EXAMPLE_ASSERT(mtx_events == 8u);
        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG,
                         "round=%lu high_wait: NO_INHERIT=%lu us vs INHERIT=%lu us (mtx_ev=%lu)",
                         round, wait_no_inh, wait_inh, mtx_events);
        tracex_example_log_summary(TAG, g_trace_buffer, sizeof(g_trace_buffer));

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1500u)));
    }
}

/** @brief 创建两个对照互斥量、同步信号量以及协调/高/中/低四级优先级线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(tx_mutex_create(&g_mtx_no_inherit, "mtx_noinh", TX_NO_INHERIT));
    EXAMPLE_CHECK(tx_mutex_create(&g_mtx_inherit, "mtx_inh", TX_INHERIT));
    EXAMPLE_CHECK(tx_semaphore_create(&g_start_low_sem, "st_low", 0u));
    EXAMPLE_CHECK(tx_semaphore_create(&g_low_locked_sem, "low_lck", 0u));
    EXAMPLE_CHECK(tx_semaphore_create(&g_start_high_sem, "st_hi", 0u));
    EXAMPLE_CHECK(tx_semaphore_create(&g_start_med_sem, "st_med", 0u));
    EXAMPLE_CHECK(tx_semaphore_create(&g_phase_done_sem, "ph_done", 0u));

    EXAMPLE_CHECK(tx_thread_create(&g_ctrl_thread, "trx_ctrl", ctrl_thread_entry, 0u, g_ctrl_stack,
                                   sizeof(g_ctrl_stack), TRACEX_PRIO_HIGHEST, TRACEX_PRIO_HIGHEST,
                                   TX_NO_TIME_SLICE, TX_AUTO_START));
    EXAMPLE_CHECK(tx_thread_create(&g_high_thread, "high_t", high_thread_entry, 0u, g_high_stack,
                                   sizeof(g_high_stack), TRACEX_PRIO_HIGH, TRACEX_PRIO_HIGH,
                                   TX_NO_TIME_SLICE, TX_AUTO_START));
    EXAMPLE_CHECK(tx_thread_create(&g_med_thread, "med_t", med_thread_entry, 0u, g_med_stack,
                                   sizeof(g_med_stack), TRACEX_PRIO_MEDIUM, TRACEX_PRIO_MEDIUM,
                                   TX_NO_TIME_SLICE, TX_AUTO_START));
    return tx_thread_create(&g_low_thread, "low_t", low_thread_entry, 0u, g_low_stack,
                            sizeof(g_low_stack), TRACEX_PRIO_LOW, TRACEX_PRIO_LOW, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
