/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 递归互斥量示例：同一持有线程多次嵌套调用 tx_mutex_get()，通过
 *        tx_mutex_info_get() 观察所有权计数 count 从 0 -> 1 -> 2 -> 3 再逐层减至 0 后才释放锁。
 */
#include "tx_example_common.h"

#define TAG "TX_MTX_REC"
#define MAX_RECURSION_DEPTH 3u

static TX_THREAD g_owner_thread;
static TX_THREAD g_peer_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_owner_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_peer_stack[TX_EX_STACK_SMALL];

static TX_MUTEX g_rec_mutex;
static TX_SEMAPHORE g_probe_go_sem;
static TX_SEMAPHORE g_probe_done_sem;

static volatile UINT g_peer_last_status = TX_SUCCESS;

/** @brief 辅助线程：受控执行一次非阻塞 tx_mutex_get(TX_NO_WAIT) 探测，检验锁是否仍被占用。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void peer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_probe_go_sem, TX_WAIT_FOREVER));
        UINT status = tx_mutex_get(&g_rec_mutex, TX_NO_WAIT);
        g_peer_last_status = status;
        if (status == TX_SUCCESS)
        {
            EXAMPLE_CHECK(tx_mutex_put(&g_rec_mutex));
        }
        EXAMPLE_CHECK(tx_semaphore_put(&g_probe_done_sem));
    }
}

/** @brief 触发对端线程做一次非阻塞试探并返回其尝试获取互斥量的状态码。
 *  @return 对端线程调用 tx_mutex_get(TX_NO_WAIT) 的返回值。
 */
static UINT probe_from_peer(void)
{
    EXAMPLE_CHECK(tx_semaphore_put(&g_probe_go_sem));
    EXAMPLE_CHECK(tx_semaphore_get(&g_probe_done_sem, TX_WAIT_FOREVER));
    return g_peer_last_status;
}

/** @brief 递归加锁操作：演示 ThreadX 互斥量对同一持有线程原生支持递归重入。
 *  @param depth 当前递归深度（1 ~ MAX_RECURSION_DEPTH）。
 */
static void recursive_lock_step(UINT depth)
{
    ULONG count = 0u;
    TX_THREAD *owner = TX_NULL;

    /* 同一线程再次获取已持有的互斥量不会自锁，而是递增所有权计数 ownership_count。 */
    EXAMPLE_CHECK(tx_mutex_get(&g_rec_mutex, TX_WAIT_FOREVER));
    EXAMPLE_CHECK(
        tx_mutex_info_get(&g_rec_mutex, TX_NULL, &count, &owner, TX_NULL, TX_NULL, TX_NULL));
    EXAMPLE_ASSERT(owner == &g_owner_thread);
    EXAMPLE_ASSERT(count == (ULONG)depth);
    EXAMPLE_LOG_INFO(TAG, "  enter depth=%u -> owner=self count=%lu", depth, count);

    if (depth < MAX_RECURSION_DEPTH)
    {
        recursive_lock_step(depth + 1u);
    }
    else
    {
        /* 在最深层（count=3）确认对端线程无法获取该互斥量。 */
        EXAMPLE_CHECK_STATUS(probe_from_peer(), TX_NOT_AVAILABLE);
    }

    /* 逐层释放：只有最外层 put 使 count 归 0 时，owner 才会清为 TX_NULL 并真正释放互斥量。 */
    EXAMPLE_CHECK(tx_mutex_put(&g_rec_mutex));
    EXAMPLE_CHECK(
        tx_mutex_info_get(&g_rec_mutex, TX_NULL, &count, &owner, TX_NULL, TX_NULL, TX_NULL));
    EXAMPLE_ASSERT(count == (ULONG)(depth - 1u));
    if (count > 0u)
    {
        EXAMPLE_ASSERT(owner == &g_owner_thread);
        /* 未完全退层前（例如 count=2 或 1），对端线程依然不能抢占该锁。 */
        EXAMPLE_CHECK_STATUS(probe_from_peer(), TX_NOT_AVAILABLE);
    }
    else
    {
        EXAMPLE_ASSERT(owner == TX_NULL);
    }
    EXAMPLE_LOG_INFO(TAG, "  leave depth=%u -> count=%lu unlocked=%u", depth, count,
                     (UINT)(owner == TX_NULL));
}

/** @brief 持有线程：每轮执行 3 层嵌套加锁/解锁并验证完全释放后对端线程可立即加锁。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void owner_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(30u)));
    EXAMPLE_LOG_INFO(TAG, "recursive mutex demo started (max_depth=%u)",
                     (unsigned)MAX_RECURSION_DEPTH);

    for (;;)
    {
        ++round;
        EXAMPLE_LOG_INFO(TAG, "=== round=%lu ===", round);
        recursive_lock_step(1u);

        /* 3 次 tx_mutex_put() 全部完成后，对端线程现在可以立即成功获取并释放互斥量。 */
        EXAMPLE_CHECK_STATUS(probe_from_peer(), TX_SUCCESS);

        example_platform_heartbeat(round);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(450u)));
    }
}

/** @brief 创建递归互斥量、探测信号量与持有/探测两个线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    UINT status = tx_mutex_create(&g_rec_mutex, "rec_mtx", TX_INHERIT);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_semaphore_create(&g_probe_go_sem, "probe_go", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_probe_done_sem, "probe_done", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_owner_thread, "owner", owner_thread_entry, 0u, g_owner_stack,
                              sizeof(g_owner_stack), TX_EX_PRIO_HIGH, TX_EX_PRIO_HIGH,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_peer_thread, "peer", peer_thread_entry, 0u, g_peer_stack,
                            sizeof(g_peer_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
