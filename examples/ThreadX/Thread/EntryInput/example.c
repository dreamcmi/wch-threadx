/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 线程入口参数示例：多个线程实例共用同一入口函数，并通过 thread_input 传入各
 *        自的配置结构体指针。
 */
#include "tx_example_common.h"

#define TAG "TX_ENTRY_IN"
#define INSTANCE_COUNT 3u

/* 确保 32 位目标上 ULONG 足以无损承载对象指针，用于 thread_input 传递配置地址。 */
_Static_assert(sizeof(ULONG) >= sizeof(uintptr_t), "ULONG must hold pointer for thread_input");

/** @brief 单个线程实例的静态只读配置。 */
typedef struct
{
    const char *label;
    UINT index;
    ULONG period_ms;
    ULONG step_delta;
} WorkerConfig;

static TX_THREAD g_worker_threads[INSTANCE_COUNT];
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stacks[INSTANCE_COUNT][TX_EX_STACK_SMALL];

/* 传入 thread_input 的配置对象必须具有静态或全局生命周期，绝不可使用函数栈上局部变量。 */
static const WorkerConfig g_worker_configs[INSTANCE_COUNT] = {
    {"fast", 0u, 200u, 1u},
    {"mid", 1u, 350u, 5u},
    {"slow", 2u, 500u, 10u},
};

static volatile ULONG g_worker_totals[INSTANCE_COUNT] = {0u, 0u, 0u};

/** @brief 多实例共享的线程入口：按 thread_input 还原专属配置并以各自周期累加计算。
 *  @param thread_input 指向静态 WorkerConfig 结构体的指针值。
 */
static void shared_worker_entry(ULONG thread_input)
{
    const WorkerConfig *cfg = (const WorkerConfig *)(uintptr_t)thread_input;
    EXAMPLE_ASSERT(cfg != NULL);
    EXAMPLE_ASSERT(cfg->index < INSTANCE_COUNT);

    ULONG cycles = 0u;
    EXAMPLE_LOG_INFO(TAG, "instance[%u]=%s period=%lums delta=%lu", cfg->index, cfg->label,
                     cfg->period_ms, cfg->step_delta);

    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(cfg->period_ms)));
        ++cycles;
        ULONG total = g_worker_totals[cfg->index] + cfg->step_delta;
        g_worker_totals[cfg->index] = total;

        if (cfg->index == 0u)
        {
            example_platform_heartbeat(cycles);
        }
        EXAMPLE_LOG_INFO(TAG, "[%s] cycle=%lu total=%lu", cfg->label, cycles, total);
    }
}

/** @brief 循环创建 3 个共享同一入口函数但参数各异的线程实例。
 *  @return TX_SUCCESS 表示全部创建成功。
 */
UINT example_init(void)
{
    static CHAR *const names[INSTANCE_COUNT] = {"inst_fast", "inst_mid", "inst_slow"};

    for (UINT i = 0u; i < INSTANCE_COUNT; ++i)
    {
        ULONG input = (ULONG)(uintptr_t)&g_worker_configs[i];
        UINT status =
            tx_thread_create(&g_worker_threads[i], names[i], shared_worker_entry, input,
                             g_worker_stacks[i], sizeof(g_worker_stacks[i]), TX_EX_PRIO_MEDIUM,
                             TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
        if (status != TX_SUCCESS)
        {
            return status;
        }
    }
    return TX_SUCCESS;
}
