/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 计数信号量管理多实例资源池示例：3 个工作线程并发竞争 2 个硬件槽位，
 *        用计数信号量控制可用容量并在满载时阻塞等待，用互斥量保护槽位分配表元数据。
 */
#include "tx_example_common.h"

#define TAG "TX_SEM_POOL"
#define POOL_SLOTS 2u
#define WORKER_COUNT 3u

static TX_THREAD g_workers[WORKER_COUNT];
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stacks[WORKER_COUNT][TX_EX_STACK_SMALL];

/* 计数信号量控制总可用槽位数（初值 = POOL_SLOTS），互斥量保护槽位占用数组元数据。 */
static TX_SEMAPHORE g_pool_sem;
static TX_MUTEX g_slot_table_mutex;

static UINT g_slot_owner[POOL_SLOTS] = {0u, 0u};
static volatile UINT g_active_slots = 0u;
static volatile ULONG g_total_releases = 0u;

/** @brief 从资源池申请一个空闲槽位（所有槽位均被占用时自动阻塞等待）。
 *  @param worker_id 申请者的工作线程编号（1 ~ WORKER_COUNT）。
 *  @param wait_option 等待选项（如 TX_WAIT_FOREVER 或有限 Tick）。
 *  @param out_slot 成功时输出分配到的槽位下标（0 ~ POOL_SLOTS-1）。
 *  @return TX_SUCCESS 表示申请成功；否则返回信号量等待错误码。
 */
static UINT pool_acquire(UINT worker_id, ULONG wait_option, UINT *out_slot)
{
    /* 1. 先通过计数信号量申请配额；配额耗尽时挂起等待，不消耗 CPU。 */
    UINT status = tx_semaphore_get(&g_pool_sem, wait_option);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    /* 2. 配额到手后加短锁扫描槽位表，确保两个线程绝不会拿到同一个槽位。 */
    EXAMPLE_CHECK(tx_mutex_get(&g_slot_table_mutex, TX_WAIT_FOREVER));
    UINT found = POOL_SLOTS;
    for (UINT i = 0u; i < POOL_SLOTS; ++i)
    {
        if (g_slot_owner[i] == 0u)
        {
            g_slot_owner[i] = worker_id;
            g_active_slots++;
            EXAMPLE_ASSERT(g_active_slots <= POOL_SLOTS);
            found = i;
            break;
        }
    }
    EXAMPLE_CHECK(tx_mutex_put(&g_slot_table_mutex));

    EXAMPLE_ASSERT(found < POOL_SLOTS);
    *out_slot = found;
    return TX_SUCCESS;
}

/** @brief 归还已占用的资源池槽位并递增信号量计数唤醒等待者。
 *  @param slot 已分配的槽位下标。
 *  @param worker_id 当前归还者的工作线程编号（用于校验所有权一致性）。
 */
static void pool_release(UINT slot, UINT worker_id)
{
    EXAMPLE_ASSERT(slot < POOL_SLOTS);

    /* 先在互斥锁内清空槽位占用标记，再释放信号量计数，防止刚唤醒的线程看到未清空槽位。 */
    EXAMPLE_CHECK(tx_mutex_get(&g_slot_table_mutex, TX_WAIT_FOREVER));
    EXAMPLE_ASSERT(g_slot_owner[slot] == worker_id);
    g_slot_owner[slot] = 0u;
    EXAMPLE_ASSERT(g_active_slots > 0u);
    g_active_slots--;
    g_total_releases++;
    EXAMPLE_CHECK(tx_mutex_put(&g_slot_table_mutex));

    EXAMPLE_CHECK(tx_semaphore_put(&g_pool_sem));
}

/** @brief 资源池竞争工作线程：反复执行“申请槽位 -> 占用 150 ms -> 归还槽位 -> 休眠 80 ms”。
 *  @param thread_input 工作线程编号（1 ~ 3）。
 */
static void pool_worker_entry(ULONG thread_input)
{
    UINT worker_id = (UINT)thread_input;

    if (worker_id == 1u)
    {
        EXAMPLE_LOG_INFO(TAG, "resource pool demo started (slots=%u workers=%u)",
                         (unsigned)POOL_SLOTS, (unsigned)WORKER_COUNT);
    }

    for (;;)
    {
        UINT slot = 0u;
        ULONG wait_start = tx_time_get();
        EXAMPLE_CHECK(pool_acquire(worker_id, TX_WAIT_FOREVER, &slot));
        ULONG wait_ms = example_ticks_to_ms(example_ticks_elapsed(wait_start, tx_time_get()));

        ULONG free_now = 0u;
        EXAMPLE_CHECK(
            tx_semaphore_info_get(&g_pool_sem, TX_NULL, &free_now, TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_LOG_INFO(TAG, "worker=%u acquired slot=%u (wait=%lums free=%lu active=%u)",
                         worker_id, slot, wait_ms, free_now, g_active_slots);

        /* 模拟占用该槽位（例如 DMA 通道或硬件加密引擎）工作 150 ms。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(150u)));

        pool_release(slot, worker_id);
        if (worker_id == 1u)
        {
            example_platform_heartbeat(g_total_releases);
        }
        EXAMPLE_LOG_INFO(TAG, "worker=%u released slot=%u (total_ops=%lu)", worker_id, slot,
                         g_total_releases);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(80u)));
    }
}

/** @brief 创建初值为 POOL_SLOTS 的资源池信号量、表保护互斥量与 3 个工作线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    static CHAR *const names[WORKER_COUNT] = {"pool_w1", "pool_w2", "pool_w3"};

    UINT status = tx_semaphore_create(&g_pool_sem, "pool_sem", POOL_SLOTS);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_mutex_create(&g_slot_table_mutex, "slot_mtx", TX_INHERIT);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    for (UINT i = 0u; i < WORKER_COUNT; ++i)
    {
        status = tx_thread_create(&g_workers[i], names[i], pool_worker_entry, (ULONG)(i + 1u),
                                  g_worker_stacks[i], sizeof(g_worker_stacks[i]), TX_EX_PRIO_MEDIUM,
                                  TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
        if (status != TX_SUCCESS)
        {
            return status;
        }
    }
    return TX_SUCCESS;
}
