/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 互斥量优先级继承与运行期验证示例：结合 tx_thread_info_get、tx_mutex_info_get
 *        与控制块有效优先级字段，动态验证低优先级线程“14 -> 6 -> 14”的完整提权与回落过程。
 */
#include "tx_example_common.h"

#define TAG "TX_MTX_INH"

static TX_THREAD g_observer_thread;
static TX_THREAD g_high_thread;
static TX_THREAD g_low_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_observer_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_high_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_low_stack[TX_EX_STACK_SMALL];

static TX_MUTEX g_inh_mutex;
static TX_SEMAPHORE g_low_go_sem;
static TX_SEMAPHORE g_low_locked_sem;
static TX_SEMAPHORE g_low_unlock_sem;
static TX_SEMAPHORE g_high_go_sem;
static TX_SEMAPHORE g_high_done_sem;

/** @brief 低优先级线程（用户优先级 14）：加锁后挂起等待释放指令，供观测线程核验继承优先级。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void low_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_low_go_sem, TX_WAIT_FOREVER));
        EXAMPLE_CHECK(tx_mutex_get(&g_inh_mutex, TX_WAIT_FOREVER));
        EXAMPLE_CHECK(tx_semaphore_put(&g_low_locked_sem));

        /* 持锁等待观测线程完成继承状态检查后再解锁。 */
        EXAMPLE_CHECK(tx_semaphore_get(&g_low_unlock_sem, TX_WAIT_FOREVER));
        EXAMPLE_CHECK(tx_mutex_put(&g_inh_mutex));
    }
}

/** @brief 高优先级线程（用户优先级 6）：竞争低优先级已持有的互斥量以触发优先级继承。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void high_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_high_go_sem, TX_WAIT_FOREVER));
        /* 此处阻塞在 g_inh_mutex 上，内核立即将持锁的 g_low_thread 有效优先级提升至 6。 */
        EXAMPLE_CHECK(tx_mutex_get(&g_inh_mutex, TX_WAIT_FOREVER));
        EXAMPLE_CHECK(tx_mutex_put(&g_inh_mutex));
        EXAMPLE_CHECK(tx_semaphore_put(&g_high_done_sem));
    }
}

/** @brief 最高优先级观测线程（优先级 4）：在竞争前、继承中、解锁后三阶段分别核验优先级变化。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void observer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(30u)));
    EXAMPLE_LOG_INFO(TAG, "mutex priority inheritance verification started");

    for (;;)
    {
        ++round;
        UINT low_base_prio = 0u;
        UINT high_state = 0u;
        ULONG mtx_count = 0u;
        TX_THREAD *mtx_owner = TX_NULL;
        TX_THREAD *first_susp = TX_NULL;
        ULONG susp_count = 0u;

        /* 阶段 1：让低优先级线程持有互斥量，此时高优先级尚未竞争。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_low_go_sem));
        EXAMPLE_CHECK(tx_semaphore_get(&g_low_locked_sem, TX_WAIT_FOREVER));

        /* 注意：tx_thread_info_get() 返回的是用户基础优先级（tx_thread_user_priority），
           而继承期间临时生效的动态优先级保存在控制块字段 tx_thread_priority 中。 */
        EXAMPLE_CHECK(tx_thread_info_get(&g_low_thread, TX_NULL, TX_NULL, TX_NULL, &low_base_prio,
                                         TX_NULL, TX_NULL, TX_NULL, TX_NULL));
        UINT eff_before = g_low_thread.tx_thread_priority;
        EXAMPLE_ASSERT(low_base_prio == TX_EX_PRIO_LOW);
        EXAMPLE_ASSERT(eff_before == TX_EX_PRIO_LOW);

        /* 阶段 2：唤醒高优先级线程并短暂休眠，使其阻塞在 g_inh_mutex 上触发继承。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_high_go_sem));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(20u)));

        EXAMPLE_CHECK(tx_thread_info_get(&g_high_thread, TX_NULL, &high_state, TX_NULL, TX_NULL,
                                         TX_NULL, TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_CHECK(tx_thread_info_get(&g_low_thread, TX_NULL, TX_NULL, TX_NULL, &low_base_prio,
                                         TX_NULL, TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_CHECK(tx_mutex_info_get(&g_inh_mutex, TX_NULL, &mtx_count, &mtx_owner, &first_susp,
                                        &susp_count, TX_NULL));

        UINT eff_during = g_low_thread.tx_thread_priority;
        EXAMPLE_ASSERT(high_state == TX_MUTEX_SUSP);
        EXAMPLE_ASSERT(mtx_owner == &g_low_thread);
        EXAMPLE_ASSERT(mtx_count == 1u);
        EXAMPLE_ASSERT(first_susp == &g_high_thread);
        EXAMPLE_ASSERT(susp_count == 1u);
        EXAMPLE_ASSERT(low_base_prio == TX_EX_PRIO_LOW);
        EXAMPLE_ASSERT(eff_during == TX_EX_PRIO_HIGH);

        /* 阶段 3：放行低优先级线程释放互斥量，等待高优先级完成加锁/解锁后核验优先级恢复。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_low_unlock_sem));
        EXAMPLE_CHECK(tx_semaphore_get(&g_high_done_sem, TX_WAIT_FOREVER));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(10u)));

        UINT eff_after = g_low_thread.tx_thread_priority;
        EXAMPLE_ASSERT(eff_after == TX_EX_PRIO_LOW);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu base=%u eff: before=%u -> during=%u -> after=%u susp=%lu",
                         round, low_base_prio, eff_before, eff_during, eff_after, susp_count);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(400u)));
    }
}

/** @brief 创建开启 TX_INHERIT 的互斥量、同步信号量与观测/高/低三个线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    UINT status = tx_mutex_create(&g_inh_mutex, "inh_mtx", TX_INHERIT);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_semaphore_create(&g_low_go_sem, "low_go", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_low_locked_sem, "low_locked", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_low_unlock_sem, "low_unlock", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_high_go_sem, "high_go", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_high_done_sem, "high_done", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_observer_thread, "observer", observer_thread_entry, 0u,
                              g_observer_stack, sizeof(g_observer_stack), TX_EX_PRIO_HIGHEST,
                              TX_EX_PRIO_HIGHEST, TX_NO_TIME_SLICE, TX_AUTO_START);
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

    return tx_thread_create(&g_low_thread, "low", low_thread_entry, 0u, g_low_stack,
                            sizeof(g_low_stack), TX_EX_PRIO_LOW, TX_EX_PRIO_LOW, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
