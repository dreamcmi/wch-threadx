/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 互斥量死锁风险演示与避免示例：
 *        阶段 1 故意交叉加锁（A->B 与 B->A），借有限超时捕获 TX_NOT_AVAILABLE 并释放首锁安全回退；
 *        阶段 2 统一采用全局固定锁序（始终先锁 A 再锁 B），以零超时、零冲突彻底消除死锁。
 */
#include "tx_example_common.h"

#define TAG "TX_MTX_DLK"
#define PHASE_CROSS_TIMEOUT_BACKOFF 1u
#define PHASE_GLOBAL_LOCK_ORDER 2u

static TX_THREAD g_coord_thread;
static TX_THREAD g_task_a_thread;
static TX_THREAD g_task_b_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_coord_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_task_a_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_task_b_stack[TX_EX_STACK_SMALL];

static TX_MUTEX g_mutex_a;
static TX_MUTEX g_mutex_b;

static TX_SEMAPHORE g_go_a_sem;
static TX_SEMAPHORE g_go_b_sem;
static TX_SEMAPHORE g_done_sem;

static volatile UINT g_current_phase = PHASE_CROSS_TIMEOUT_BACKOFF;
static volatile ULONG g_phase1_backoffs = 0u;
static volatile ULONG g_phase1_recovered = 0u;
static volatile ULONG g_phase2_ordered_ops = 0u;

/** @brief 演示双锁线程公共入口：按 g_current_phase 分别执行“交叉加锁超时回退”与“固定锁序”。
 *  @param thread_input 线程编号（0 表示 Task A，1 表示 Task B）。
 */
static void lock_order_task_entry(ULONG thread_input)
{
    UINT id = (UINT)thread_input;
    TX_SEMAPHORE *go_sem = (id == 0u) ? &g_go_a_sem : &g_go_b_sem;
    const ULONG backoff_timeout = example_ms_to_ticks(100u);

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(go_sem, TX_WAIT_FOREVER));

        if (g_current_phase == PHASE_CROSS_TIMEOUT_BACKOFF)
        {
            /* 阶段 1（危险模式演示）：Task A 按 A->B 加锁，Task B 按 B->A 反向加锁！
               若使用 TX_WAIT_FOREVER 将立刻形成循环等待永久死锁；此处用有限超时打破僵局。 */
            TX_MUTEX *first = (id == 0u) ? &g_mutex_a : &g_mutex_b;
            TX_MUTEX *second = (id == 0u) ? &g_mutex_b : &g_mutex_a;

            EXAMPLE_CHECK(tx_mutex_get(first, TX_WAIT_FOREVER));
            /* 短暂休眠 40 ms，确保对端线程顺利拿到另一把锁从而必然形成 AB/BA 交叉僵局。 */
            EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(40u)));

            UINT st = tx_mutex_get(second, backoff_timeout);
            if (st == TX_NOT_AVAILABLE)
            {
                /* 超时检测到死锁风险：立即释放已持有的第一把锁完成安全回退！ */
                EXAMPLE_CHECK(tx_mutex_put(first));
                g_phase1_backoffs++;
            }
            else
            {
                /* 若对端抢先超时并释放了首锁，本端可能顺势拿齐双锁并正常收尾。 */
                EXAMPLE_CHECK_STATUS(st, TX_SUCCESS);
                EXAMPLE_CHECK(tx_mutex_put(second));
                EXAMPLE_CHECK(tx_mutex_put(first));
                g_phase1_recovered++;
            }
        }
        else
        {
            /* 阶段 2（推荐方案）：所有线程严格遵守全局锁序——始终先锁 g_mutex_a，再锁 g_mutex_b，
               解锁按逆序 g_mutex_b -> g_mutex_a。循环等待条件被彻底破坏，绝无死锁可能。 */
            EXAMPLE_CHECK(tx_mutex_get(&g_mutex_a, TX_WAIT_FOREVER));
            EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(25u)));
            EXAMPLE_CHECK(tx_mutex_get(&g_mutex_b, TX_WAIT_FOREVER));

            g_phase2_ordered_ops++;

            EXAMPLE_CHECK(tx_mutex_put(&g_mutex_b));
            EXAMPLE_CHECK(tx_mutex_put(&g_mutex_a));
        }

        EXAMPLE_CHECK(tx_semaphore_put(&g_done_sem));
    }
}

/** @brief 协调线程：每轮依次驱动阶段 1（超时回退脱困）与阶段 2（固定全局锁序无死锁）。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void coord_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(30u)));
    EXAMPLE_LOG_INFO(TAG, "deadlock risk backoff vs global lock-order demo started");

    for (;;)
    {
        ++round;
        TX_THREAD *owner_a = TX_NULL;
        TX_THREAD *owner_b = TX_NULL;

        /* 驱动阶段 1：交叉加锁 + 100 ms 超时安全回退。 */
        ULONG backoffs_before = g_phase1_backoffs;
        g_current_phase = PHASE_CROSS_TIMEOUT_BACKOFF;
        EXAMPLE_CHECK(tx_semaphore_put(&g_go_a_sem));
        EXAMPLE_CHECK(tx_semaphore_put(&g_go_b_sem));
        EXAMPLE_CHECK(tx_semaphore_get(&g_done_sem, TX_WAIT_FOREVER));
        EXAMPLE_CHECK(tx_semaphore_get(&g_done_sem, TX_WAIT_FOREVER));
        EXAMPLE_ASSERT(g_phase1_backoffs > backoffs_before);

        /* 核验两把锁在回退后均已彻底归还，无残留死锁或锁泄漏。 */
        EXAMPLE_CHECK(
            tx_mutex_info_get(&g_mutex_a, TX_NULL, TX_NULL, &owner_a, TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_CHECK(
            tx_mutex_info_get(&g_mutex_b, TX_NULL, TX_NULL, &owner_b, TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(owner_a == TX_NULL && owner_b == TX_NULL);

        /* 驱动阶段 2：固定全局锁序（始终 A -> B），两线程均以 TX_WAIT_FOREVER 无阻塞僵局完成。 */
        g_current_phase = PHASE_GLOBAL_LOCK_ORDER;
        EXAMPLE_CHECK(tx_semaphore_put(&g_go_a_sem));
        EXAMPLE_CHECK(tx_semaphore_put(&g_go_b_sem));
        EXAMPLE_CHECK(tx_semaphore_get(&g_done_sem, TX_WAIT_FOREVER));
        EXAMPLE_CHECK(tx_semaphore_get(&g_done_sem, TX_WAIT_FOREVER));
        EXAMPLE_ASSERT(g_phase2_ordered_ops == round * 2u);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu P1(cross_backoff=%lu rec=%lu) P2(ordered_ok=%lu)", round,
                         g_phase1_backoffs, g_phase1_recovered, g_phase2_ordered_ops);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(350u)));
    }
}

/** @brief 创建两把互斥量、协调信号量以及协调/Task A/Task B 三个线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    UINT status = tx_mutex_create(&g_mutex_a, "mutex_a", TX_INHERIT);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_mutex_create(&g_mutex_b, "mutex_b", TX_INHERIT);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_semaphore_create(&g_go_a_sem, "go_a", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_go_b_sem, "go_b", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_done_sem, "done_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_coord_thread, "coord", coord_thread_entry, 0u, g_coord_stack,
                              sizeof(g_coord_stack), TX_EX_PRIO_HIGH, TX_EX_PRIO_HIGH,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_task_a_thread, "task_a", lock_order_task_entry, 0u, g_task_a_stack,
                              sizeof(g_task_a_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_task_b_thread, "task_b", lock_order_task_entry, 1u, g_task_b_stack,
                            sizeof(g_task_b_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
