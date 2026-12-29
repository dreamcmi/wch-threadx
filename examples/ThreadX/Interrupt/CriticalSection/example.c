/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 临界区保护示例：使用 TX_INTERRUPT_SAVE_AREA / TX_DISABLE / TX_RESTORE
 *        保护多线程与定时器回调共享的多字段结构，并演示嵌套保存/恢复语义。
 */
#include "tx_example_common.h"

#define TAG "TX_CRIT"

typedef struct
{
    ULONG seq;
    ULONG worker_a_cnt;
    ULONG worker_b_cnt;
    ULONG timer_cnt;
    ULONG checksum;
} shared_record_t;

static TX_THREAD g_worker_a;
static TX_THREAD g_worker_b;
static EXAMPLE_STACK_ALIGN UCHAR g_stack_a[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_stack_b[TX_EX_STACK_SMALL];
static TX_TIMER g_fast_timer;

static shared_record_t g_shared;

/** @brief 计算共享记录的一致性校验和（须在关中断保护内调用）。
 *  @param rec 记录指针。
 *  @return 校验和。
 */
static ULONG record_checksum(const shared_record_t *rec)
{
    return (rec->seq ^ 0x5A5A5A5AUL) + rec->worker_a_cnt + rec->worker_b_cnt + rec->timer_cnt;
}

/** @brief 内层辅助函数：独立声明 TX_INTERRUPT_SAVE_AREA，演示嵌套临界区安全恢复。
 *  @details 调用者若已处于 TX_DISABLE 状态，本函数的 TX_RESTORE 只会恢复为“保持关中断”，
 *           不会提前打开全局中断破坏外层临界区原子性。
 */
static void nested_commit_checksum(void)
{
    TX_INTERRUPT_SAVE_AREA

    TX_DISABLE
    g_shared.seq++;
    g_shared.checksum = record_checksum(&g_shared);
    TX_RESTORE
}

/** @brief 原子更新共享记录的某个字段并调用内层嵌套临界区提交校验和。
 *  @param source 更新来源：0=worker_a，1=worker_b，2=timer。
 */
static void atomic_update_shared(UINT source)
{
    TX_INTERRUPT_SAVE_AREA

    /* 关中断临界区必须极短：仅做内存读写与简单运算，严禁阻塞或输出日志。 */
    TX_DISABLE
    if (source == 0u)
    {
        g_shared.worker_a_cnt++;
    }
    else if (source == 1u)
    {
        g_shared.worker_b_cnt++;
    }
    else
    {
        g_shared.timer_cnt++;
    }
    /* 外层仍持有中断屏蔽时调用带自身临界区的内层函数，验证嵌套恢复语义。 */
    nested_commit_checksum();
    TX_RESTORE
}

/** @brief 原子快照读取共享记录，防止读取到跨线程/ISR 写到一半的撕裂数据。
 *  @param out 输出快照结构体。
 */
static void atomic_snapshot_shared(shared_record_t *out)
{
    TX_INTERRUPT_SAVE_AREA

    TX_DISABLE
    *out = g_shared;
    TX_RESTORE
}

/** @brief 高频周期定时器回调（可能运行在 ISR 上下文）：与两个线程并发修改同一共享结构。
 *  @param input 定时器参数（未使用）。
 */
static void fast_timer_callback(ULONG input)
{
    EXAMPLE_UNUSED(input);
    atomic_update_shared(2u);
}

/** @brief 工作线程 A：周期执行临界区更新并校验快照不变量。
 *  @param thread_input 线程参数（未使用）。
 */
static void worker_a_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "critical section demo started (nested TX_DISABLE/TX_RESTORE)");
    for (;;)
    {
        for (UINT i = 0u; i < 20u; ++i)
        {
            atomic_update_shared(0u);
        }

        shared_record_t snap;
        atomic_snapshot_shared(&snap);

        /* 验证多字段更新的原子性：总序号与各来源计数之和及校验和严格一致。 */
        EXAMPLE_ASSERT(snap.seq == snap.worker_a_cnt + snap.worker_b_cnt + snap.timer_cnt);
        EXAMPLE_ASSERT(snap.checksum == record_checksum(&snap));

        ++round;
        example_platform_heartbeat(round);
        if (round % 10u == 0u)
        {
            EXAMPLE_LOG_INFO(TAG, "round=%lu seq=%lu a=%lu b=%lu tmr=%lu chk=OK", round, snap.seq,
                             snap.worker_a_cnt, snap.worker_b_cnt, snap.timer_cnt);
        }
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(25u)));
    }
}

/** @brief 工作线程 B：以不同节奏并发更新共享结构并做一致性校验。
 *  @param thread_input 线程参数（未使用）。
 */
static void worker_b_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    for (;;)
    {
        for (UINT i = 0u; i < 15u; ++i)
        {
            atomic_update_shared(1u);
        }
        shared_record_t snap;
        atomic_snapshot_shared(&snap);
        EXAMPLE_ASSERT(snap.seq == snap.worker_a_cnt + snap.worker_b_cnt + snap.timer_cnt);
        EXAMPLE_ASSERT(snap.checksum == record_checksum(&snap));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(17u)));
    }
}

/** @brief 初始化共享结构、启动 10 ms 定时器并创建两个并发线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    memset(&g_shared, 0, sizeof(g_shared));
    g_shared.checksum = record_checksum(&g_shared);

    const ULONG timer_ticks = example_ms_to_ticks(10u);
    EXAMPLE_CHECK(tx_timer_create(&g_fast_timer, "crit_tmr", fast_timer_callback, 0u, timer_ticks,
                                  timer_ticks, TX_AUTO_ACTIVATE));
    EXAMPLE_CHECK(tx_thread_create(&g_worker_a, "worker_a", worker_a_entry, 0u, g_stack_a,
                                   sizeof(g_stack_a), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                                   TX_NO_TIME_SLICE, TX_AUTO_START));
    return tx_thread_create(&g_worker_b, "worker_b", worker_b_entry, 0u, g_stack_b,
                            sizeof(g_stack_b), TX_EX_PRIO_HIGH, TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
