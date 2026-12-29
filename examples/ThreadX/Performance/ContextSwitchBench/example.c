/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 双线程乒乓上下文切换基准测试：使用平台高精度计数器统计单次切换周期与耗时。
 */
#include "tx_example_common.h"

#define TAG "TX_CSW"

#define BENCH_ROUNDS 200u

static TX_THREAD g_ping_thread;
static TX_THREAD g_pong_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_ping_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_pong_stack[TX_EX_STACK_SMALL];

static TX_SEMAPHORE g_sem_to_pong;
static TX_SEMAPHORE g_sem_to_ping;

/** @brief 高优先级 Pong 线程：被 Ping 唤醒后立刻回发信号量并再次阻塞，构成单次往返切换。
 *  @param thread_input 线程参数（未使用）。
 */
static void pong_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_sem_to_pong, TX_WAIT_FOREVER));
        EXAMPLE_CHECK(tx_semaphore_put(&g_sem_to_ping));
    }
}

/** @brief Ping 测量线程：连续执行 BENCH_ROUNDS 轮乒乓切换，统计平均/最小/最大耗时。
 *  @param thread_input 线程参数（未使用）。
 */
static void ping_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    const ULONG freq_hz = example_platform_cycle_freq_hz();
    ULONG batch = 0u;

    EXAMPLE_LOG_INFO(TAG, "context switch benchmark started (rounds=%u, switches=%u, freq=%lu Hz)",
                     BENCH_ROUNDS, BENCH_ROUNDS * 2u, freq_hz);

    for (;;)
    {
        ++batch;
        ULONG total_cycles = 0u;
        ULONG min_round_cycles = 0xFFFFFFFFUL;
        ULONG max_round_cycles = 0u;

        /* 先做一轮预热，减少冷缓存或指令预取对首批样本的影响。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_sem_to_pong));
        EXAMPLE_CHECK(tx_semaphore_get(&g_sem_to_ping, TX_WAIT_FOREVER));

        for (UINT i = 0u; i < BENCH_ROUNDS; ++i)
        {
            ULONG t0 = example_platform_cycle_get();
            /* put 触发立刻抢占至更高优先级 pong；pong put 并阻塞后切回 ping。
               每轮恰好包含 2 次上下文切换（ping->pong 与 pong->ping）及 2 对信号量操作。 */
            EXAMPLE_CHECK(tx_semaphore_put(&g_sem_to_pong));
            EXAMPLE_CHECK(tx_semaphore_get(&g_sem_to_ping, TX_WAIT_FOREVER));
            ULONG dt = (ULONG)(example_platform_cycle_get() - t0);

            total_cycles += dt;
            if (dt < min_round_cycles)
            {
                min_round_cycles = dt;
            }
            if (dt > max_round_cycles)
            {
                max_round_cycles = dt;
            }
        }

        const ULONG total_switches = (ULONG)BENCH_ROUNDS * 2u;
        ULONG avg_cyc_per_sw = total_cycles / total_switches;
        ULONG min_cyc_per_sw = min_round_cycles / 2u;
        ULONG max_cyc_per_sw = max_round_cycles / 2u;
        ULONG avg_ns_per_sw = 0u;
        if (freq_hz != 0u)
        {
            avg_ns_per_sw = (ULONG)(((ULONG64)total_cycles * 1000000000ULL) /
                                    ((ULONG64)freq_hz * (ULONG64)total_switches));
        }

        example_platform_heartbeat(batch);
        EXAMPLE_LOG_INFO(TAG, "batch=%lu avg=%lu cyc/sw (%lu.%03lu us) min=%lu max=%lu cyc/sw",
                         batch, avg_cyc_per_sw, avg_ns_per_sw / 1000u, avg_ns_per_sw % 1000u,
                         min_cyc_per_sw, max_cyc_per_sw);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 创建双信号量与高/中优先级乒乓线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(tx_semaphore_create(&g_sem_to_pong, "to_pong", 0u));
    EXAMPLE_CHECK(tx_semaphore_create(&g_sem_to_ping, "to_ping", 0u));

    /* Pong 优先级高于 Ping，保证 Ping 调用 tx_semaphore_put() 时立刻发生抢占切换。 */
    EXAMPLE_CHECK(tx_thread_create(&g_pong_thread, "pong", pong_thread_entry, 0u, g_pong_stack,
                                   sizeof(g_pong_stack), TX_EX_PRIO_HIGHEST, TX_EX_PRIO_HIGHEST,
                                   TX_NO_TIME_SLICE, TX_AUTO_START));
    return tx_thread_create(&g_ping_thread, "ping", ping_thread_entry, 0u, g_ping_stack,
                            sizeof(g_ping_stack), TX_EX_PRIO_HIGH, TX_EX_PRIO_HIGH,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
