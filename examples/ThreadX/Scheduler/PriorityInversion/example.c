/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 优先级反转现象演示：互斥锁关闭优先级继承（TX_NO_INHERIT），导致低优先级持有者
 *        被无关的中优先级线程长时间抢占，进而间接阻塞高优先级线程。
 */
#include "tx_example_common.h"

#define TAG "TX_PRIO_INV"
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

static volatile UINT g_high_waiting = 0u;
static volatile UINT g_med_ran_during_wait = 0u;

/** @brief 在当前线程中模拟指定毫秒数的纯 CPU 密集计算（非同步轮询，仅用于展示调度抢占）。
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

/** @brief 低优先级线程（优先级 14）：先持锁，后在未开启继承的条件下被中优先级线程插队延迟。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void low_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_low_go_sem, TX_WAIT_FOREVER));

        /* 1. 低优先级线程先获得共享互斥锁（TX_NO_INHERIT）。 */
        EXAMPLE_CHECK(tx_mutex_get(&g_shared_mutex, TX_WAIT_FOREVER));
        g_med_ran_during_wait = 0u;

        /* 2. 唤醒高优先级线程，使其立即抢占并尝试竞争同一互斥锁。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_high_go_sem));

        /* 5. 由于未开启优先级继承，中优先级线程先跑完 80 ms 后，低优先级线程才得以继续。 */
        simulate_cpu_work_ms(LOW_WORK_MS);
        EXAMPLE_CHECK(tx_mutex_put(&g_shared_mutex));
    }
}

/** @brief 中优先级线程（优先级 10）：不访问共享锁，但抢占了持有锁的低优先级线程。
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
        /* 4. 模拟 80 ms 无关中等优先级计算任务，直接拉长高优先级线程的等待延迟。 */
        simulate_cpu_work_ms(MED_WORK_MS);
    }
}

/** @brief 高优先级线程（优先级 6）：等待低优先级持有的锁，观测并量化优先级反转带来的额外延迟。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void high_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "priority inversion demo started (mutex=TX_NO_INHERIT)");
    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_high_go_sem, TX_WAIT_FOREVER));
        ++round;

        /* 3. 先将无关的中优先级线程置为就绪（此时本线程优先级 6 更高，不会立即切换），
              随后立即阻塞在 g_shared_mutex 上，触发经典的优先级反转场景。 */
        g_high_waiting = 1u;
        ULONG wait_start = tx_time_get();
        EXAMPLE_CHECK(tx_semaphore_put(&g_med_go_sem));
        EXAMPLE_CHECK(tx_mutex_get(&g_shared_mutex, TX_WAIT_FOREVER));
        ULONG wait_ticks = example_ticks_elapsed(wait_start, tx_time_get());
        g_high_waiting = 0u;

        /* 6. 释放互斥锁并校验：中优先级线程确实插队运行，导致等待时长 >= 80 ms + 20 ms。 */
        EXAMPLE_CHECK(tx_mutex_put(&g_shared_mutex));
        EXAMPLE_ASSERT(g_med_ran_during_wait == 1u);
        EXAMPLE_ASSERT(wait_ticks >= example_ms_to_ticks(MED_WORK_MS));

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu INVERSION! high_wait=%lums med_interfered=%u", round,
                         example_ticks_to_ms(wait_ticks), g_med_ran_during_wait);

        /* 休眠 400 ms 让低优先级线程回到 g_low_go_sem，随后开启下一轮。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(400u)));
        EXAMPLE_CHECK(tx_semaphore_put(&g_low_go_sem));
    }
}

/** @brief 创建关闭继承（TX_NO_INHERIT）的互斥锁、同步信号量与高/中/低三线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    /* 故意传入 TX_NO_INHERIT 以复现经典的三线程优先级反转现象。 */
    UINT status = tx_mutex_create(&g_shared_mutex, "no_inh_mtx", TX_NO_INHERIT);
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
