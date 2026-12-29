/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 多线程汇合屏障与阶段广播同步示例：使用双阶段握手消除循环屏障的广播竞态。
 */
#include "tx_example_common.h"

#define TAG "TX_EF_SYNC"

#define WORKER_COUNT 3u

/* 阶段 A 到达位（bit 0..2）与阶段 B 完成位（bit 4..6）。 */
#define EVT_ARRIVED(id) (1UL << (id))
#define EVT_ARRIVED_ALL ((1UL << WORKER_COUNT) - 1UL)
#define EVT_FINISHED(id) (1UL << (4u + (id)))
#define EVT_FINISHED_ALL (((1UL << WORKER_COUNT) - 1UL) << 4u)

/* 协调者向全部工作线程广播的两个阶段放行位（不自动清除，由协调者确认全部通过后清零）。 */
#define EVT_STAGE_GO (1UL << 8)
#define EVT_ROUND_NEXT (1UL << 9)

static TX_EVENT_FLAGS_GROUP g_sync_events;

static TX_THREAD g_coord_thread;
static TX_THREAD g_worker_threads[WORKER_COUNT];
static EXAMPLE_STACK_ALIGN UCHAR g_coord_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stacks[WORKER_COUNT][TX_EX_STACK_SMALL];

/* 各工作线程独立统计已完成轮次（每线程只写自身槽位，协调者汇合后读取）。 */
static volatile ULONG g_worker_rounds[WORKER_COUNT];

/** @brief 工作线程入口：异步完成阶段 A -> 抵达汇合屏障 -> 等协调者广播 GO -> 执行阶段 B ->
 * 等待下轮广播。
 *  @param worker_id 工作线程编号（0、1、2）。
 */
static void worker_thread_entry(ULONG worker_id)
{
    /* 刻意错开各线程阶段 A 耗时（60 / 120 / 180 ms），验证早到线程会停在屏障处等待最慢成员。 */
    const ULONG stage_a_ms = 60u * (worker_id + 1u);
    ULONG round = 0u;

    for (;;)
    {
        ULONG actual = 0u;
        ++round;

        /* 1. 阶段 A：并行预处理，各线程完成时刻不同。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(stage_a_ms)));

        /* 2. 向汇合屏障签到并等待全体放行广播（使用 TX_OR 保留模式，让 3 个线程都能看到 GO）。 */
        EXAMPLE_CHECK(tx_event_flags_set(&g_sync_events, EVT_ARRIVED(worker_id), TX_OR));
        EXAMPLE_CHECK(
            tx_event_flags_get(&g_sync_events, EVT_STAGE_GO, TX_OR, &actual, TX_WAIT_FOREVER));

        /* 3. 阶段 B：全体同步起跑并执行 40 ms 协作计算。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(40u)));
        g_worker_rounds[worker_id] = round;

        /* 4. 汇报阶段 B 完成，等待协调者广播下一轮起点（防止快线程抢先进入下轮污染屏障）。 */
        EXAMPLE_CHECK(tx_event_flags_set(&g_sync_events, EVT_FINISHED(worker_id), TX_OR));
        EXAMPLE_CHECK(
            tx_event_flags_get(&g_sync_events, EVT_ROUND_NEXT, TX_OR, &actual, TX_WAIT_FOREVER));
    }
}

/** @brief 协调线程（高优先级）：收齐全部签到后广播放行，收齐全部完成后安全清除广播位开启下一轮。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void coordinator_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "barrier coordinator started for %u workers", (unsigned)WORKER_COUNT);
    for (;;)
    {
        ULONG actual = 0u;
        ++round;
        ULONG t0 = tx_time_get();

        /* 阶段 1：TX_AND_CLEAR 阻塞等待全部 3 个工作线程抵达屏障。 */
        EXAMPLE_CHECK(tx_event_flags_get(&g_sync_events, EVT_ARRIVED_ALL, TX_AND_CLEAR, &actual,
                                         TX_WAIT_FOREVER));
        ULONG arrive_ms = example_ticks_to_ms(example_ticks_elapsed(t0, tx_time_get()));

        /* 此时所有工作线程必然已通过上一轮的 EVT_ROUND_NEXT，可无竞态地清零 EVT_ROUND_NEXT。 */
        EXAMPLE_CHECK(tx_event_flags_set(&g_sync_events, ~EVT_ROUND_NEXT, TX_AND));

        /* 广播 EVT_STAGE_GO，一次性唤醒全部 3 个在屏障上等待的工作线程。 */
        EXAMPLE_CHECK(tx_event_flags_set(&g_sync_events, EVT_STAGE_GO, TX_OR));

        /* 阶段 2：等待全部 3 个工作线程完成阶段 B。 */
        EXAMPLE_CHECK(tx_event_flags_get(&g_sync_events, EVT_FINISHED_ALL, TX_AND_CLEAR, &actual,
                                         TX_WAIT_FOREVER));

        /* 此时全部线程必然已越过 EVT_STAGE_GO，可安全清零 EVT_STAGE_GO。 */
        EXAMPLE_CHECK(tx_event_flags_set(&g_sync_events, ~EVT_STAGE_GO, TX_AND));

        for (ULONG i = 0u; i < WORKER_COUNT; ++i)
        {
            EXAMPLE_ASSERT(g_worker_rounds[i] == round);
        }

        ULONG total_ms = example_ticks_to_ms(example_ticks_elapsed(t0, tx_time_get()));
        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu barrier=%lu ms total=%lu ms workers=(%lu,%lu,%lu)", round,
                         arrive_ms, total_ms, g_worker_rounds[0], g_worker_rounds[1],
                         g_worker_rounds[2]);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(250u)));

        /* 广播开启下一轮。 */
        EXAMPLE_CHECK(tx_event_flags_set(&g_sync_events, EVT_ROUND_NEXT, TX_OR));
    }
}

/** @brief 创建同步事件标志组、1 个协调线程和 3 个工作线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    static TX_NAME_CONST CHAR *const k_worker_names[WORKER_COUNT] = {"sync_w0", "sync_w1",
                                                                     "sync_w2"};

    UINT status = tx_event_flags_create(&g_sync_events, "barrier_ef");
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_coord_thread, "sync_coord", coordinator_thread_entry, 0u,
                              g_coord_stack, sizeof(g_coord_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    for (ULONG i = 0u; i < WORKER_COUNT; ++i)
    {
        status = tx_thread_create(&g_worker_threads[i], k_worker_names[i], worker_thread_entry, i,
                                  g_worker_stacks[i], sizeof(g_worker_stacks[i]), TX_EX_PRIO_MEDIUM,
                                  TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
        if (status != TX_SUCCESS)
        {
            return status;
        }
    }

    return TX_SUCCESS;
}
