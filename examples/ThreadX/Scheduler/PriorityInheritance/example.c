/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 优先级继承消除反转示例：在三线程场景中将互斥锁改为 TX_INHERIT，高优先级阻塞时
 *        内核临时将低优先级持锁线程提权至高优先级，彻底阻断中优先级线程插队。
 */
#include "tx_example_common.h"

#define TAG "TX_PRIO_INH"
#define LOW_WORK_MS 20u
#define MED_WORK_MS 80u

static TX_THREAD g_high_thread;
static TX_THREAD g_med_thread;
static TX_THREAD g_low_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_high_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_med_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_low_stack[TX_EX_STACK_SMALL];

static TX_MUTEX g_shared_mutex;
static TX_SEMAPHORE g_low_go_sem;
static TX_SEMAPHORE g_high_go_sem;
static TX_SEMAPHORE g_med_go_sem;
static TX_SEMAPHORE g_med_done_sem;

static volatile UINT g_high_waiting = 0u;
static volatile UINT g_med_ran_during_wait = 0u;
static volatile UINT g_low_inherited_prio = TX_EX_PRIO_LOW;

/** @brief 模拟指定毫秒数的纯 CPU 密集计算（非同步轮询，仅用于展示调度抢占）。
 *  @param ms 持续计算的毫秒数。
 */
static void simulate_cpu_work_ms(ULONG ms)
{
    const ULONG ticks = example_ms_to_ticks(ms);
    const ULONG start = tx_time_get();
    volatile ULONG acc = 0u;

    while (example_ticks_elapsed(start, tx_time_get()) < ticks)
    {
        acc++;
    }
    EXAMPLE_UNUSED(acc);
}

/** @brief 低优先级线程（基础优先级 14）：持锁期间被临时提权至 6，优先于中优先级（10）快速释放锁。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void low_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_low_go_sem, TX_WAIT_FOREVER));

        /* 1. 低优先级线程先获得开启了 TX_INHERIT 的互斥锁。 */
        EXAMPLE_CHECK(tx_mutex_get(&g_shared_mutex, TX_WAIT_FOREVER));
        g_med_ran_during_wait = 0u;
        g_low_inherited_prio = TX_EX_PRIO_LOW;

        /* 2. 唤醒高优先级线程，使其立即抢占并阻塞在 g_shared_mutex 上。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_high_go_sem));

        /* 4. 高优先级阻塞瞬间，内核已将本线程有效优先级 tx_thread_priority 从 14 提升至 6，
              因此本线程击败就绪的中优先级线程（10）立即继续执行临界区！ */
        g_low_inherited_prio = g_low_thread.tx_thread_priority;
        simulate_cpu_work_ms(LOW_WORK_MS);

        /* 5. 解锁瞬间内核自动恢复本线程有效优先级回 14，并将锁移交给高优先级线程。 */
        EXAMPLE_CHECK(tx_mutex_put(&g_shared_mutex));
    }
}

/** @brief 中优先级线程（优先级 10）：在高优先级完成之前无法插队，只在之后平稳运行。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void med_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_med_go_sem, TX_WAIT_FOREVER));
        if (g_high_waiting != 0u)
        {
            g_med_ran_during_wait = 1u;
        }
        simulate_cpu_work_ms(MED_WORK_MS);
        EXAMPLE_CHECK(tx_semaphore_put(&g_med_done_sem));
    }
}

/** @brief 高优先级线程（优先级 6）：核验等待延迟缩短至约 20 ms 且未被中优先级线程干扰。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void high_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "priority inheritance demo started (mutex=TX_INHERIT)");
    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_high_go_sem, TX_WAIT_FOREVER));
        ++round;

        /* 3. 就绪中优先级线程后立即请求互斥锁；内核自动将持锁的低优先级线程提权至 6。 */
        g_high_waiting = 1u;
        ULONG wait_start = tx_time_get();
        EXAMPLE_CHECK(tx_semaphore_put(&g_med_go_sem));
        EXAMPLE_CHECK(tx_mutex_get(&g_shared_mutex, TX_WAIT_FOREVER));
        ULONG wait_ticks = example_ticks_elapsed(wait_start, tx_time_get());
        g_high_waiting = 0u;

        EXAMPLE_CHECK(tx_mutex_put(&g_shared_mutex));

        /* 核验：低优先级确实临时继承了优先级 6，中优先级未插队，等待时间远小于 80 ms。 */
        EXAMPLE_ASSERT(g_low_inherited_prio == TX_EX_PRIO_HIGH);
        EXAMPLE_ASSERT(g_med_ran_during_wait == 0u);
        EXAMPLE_ASSERT(wait_ticks < example_ms_to_ticks(MED_WORK_MS));

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu PROTECTED! high_wait=%lums low_eff_prio=%u med_hit=%u",
                         round, example_ticks_to_ms(wait_ticks), g_low_inherited_prio,
                         g_med_ran_during_wait);

        /* 等待中优先级线程在高优先级结束后顺利跑完，再休眠进入下一轮。 */
        EXAMPLE_CHECK(tx_semaphore_get(&g_med_done_sem, TX_WAIT_FOREVER));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(300u)));
        EXAMPLE_CHECK(tx_semaphore_put(&g_low_go_sem));
    }
}

/** @brief 创建开启优先级继承（TX_INHERIT）的互斥锁、同步信号量与高/中/低三线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    /* 关键改动：传入 TX_INHERIT 开启优先级继承，消除无界优先级反转。 */
    UINT status = tx_mutex_create(&g_shared_mutex, "inh_mtx", TX_INHERIT);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_semaphore_create(&g_low_go_sem, "low_go", 1u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_high_go_sem, "high_go", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_med_go_sem, "med_go", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_med_done_sem, "med_done", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_high_thread, "high", high_thread_entry, 0u, g_high_stack,
                              sizeof(g_high_stack), TX_EX_PRIO_HIGH, TX_EX_PRIO_HIGH,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_med_thread, "medium", med_thread_entry, 0u, g_med_stack,
                              sizeof(g_med_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_low_thread, "low", low_thread_entry, 0u, g_low_stack,
                            sizeof(g_low_stack), TX_EX_PRIO_LOW, TX_EX_PRIO_LOW, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
