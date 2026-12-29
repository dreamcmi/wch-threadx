/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 线程栈水位检查与溢出通知示例：演示 TX_ENABLE_STACK_CHECKING 下的栈高水位统计、
 *        受控哨兵改写触发 tx_thread_stack_error_notify 回调与安全恢复。
 */
#include "tx_example_common.h"

#define TAG "TX_STACK_CHK"

#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 4)
#define PROBE_FRAME_BYTES 16u
#define PROBE_DEPTH 2u
#else
#define PROBE_FRAME_BYTES 32u
#define PROBE_DEPTH 3u
#endif

static TX_THREAD g_monitor_thread;
static TX_THREAD g_probe_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_monitor_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_probe_stack[TX_EX_STACK_MEDIUM];

static TX_SEMAPHORE g_probe_go_sem;
static TX_SEMAPHORE g_probe_done_sem;

static volatile ULONG g_stack_error_count = 0u;
static TX_THREAD *volatile g_stack_error_thread = TX_NULL;
static volatile UINT g_controlled_test_active = 0u;
static volatile UINT g_probe_action = 0u;

/** @brief 自定义线程栈错误回调：由 ThreadX 在关中断的栈检查路径中调用。
 *  @param thread_ptr 被检测到栈哨兵异常的线程控制块指针。
 *  @details 本回调处于关中断上下文，绝不可调用阻塞 API 或输出长日志。
 *           对本例受控探针线程的演练哨兵改写，仅记录并恢复哨兵字；对任何非预期真实溢出仍停机。
 */
static void custom_stack_error_handler(TX_THREAD *thread_ptr)
{
    if (thread_ptr == &g_probe_thread && g_controlled_test_active != 0u)
    {
        g_stack_error_count++;
        g_stack_error_thread = thread_ptr;
        g_controlled_test_active = 0u;
        /* 仅恢复探针线程自有栈底哨兵字，不触碰任何相邻全局/栈内存。 */
        *((volatile ULONG *)thread_ptr->tx_thread_stack_start) = (ULONG)TX_STACK_FILL;
        return;
    }

    /* 发生真实栈溢出时绝不掩盖错误，立即交由平台故障停机。 */
    example_platform_abort(TX_THREAD_ERROR);
}

/** @brief 受控递归函数：在安全余量内适度消耗栈帧，用于演示高水位上升。
 *  @param depth 剩余递归层数。
 *  @return 校验和（防止编译器优化掉局部栈数组）。
 */
static __attribute__((noinline)) ULONG consume_stack_safely(UINT depth)
{
    volatile UCHAR scratch[PROBE_FRAME_BYTES];
    ULONG sum = 0u;

    for (UINT i = 0u; i < PROBE_FRAME_BYTES; ++i)
    {
        scratch[i] = (UCHAR)(depth + i);
        sum += scratch[i];
    }
    if (depth > 1u)
    {
        sum += consume_stack_safely(depth - 1u);
    }
    return sum;
}

/** @brief 探针线程：按监控线程指令分别执行受控栈消耗与安全哨兵触发演练。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void probe_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_probe_go_sem, TX_WAIT_FOREVER));

        if (g_probe_action == 1u)
        {
            /* 动作 1：在安全范围内调用多层局部栈帧，观察高水位上升。 */
            ULONG acc = consume_stack_safely(PROBE_DEPTH);
            EXAMPLE_ASSERT(acc > 0u);
        }
        else if (g_probe_action == 2u)
        {
#ifdef TX_ENABLE_STACK_CHECKING
            /* 动作 2：先确认当前栈底远未触及活动 SP，再仅改写自身栈底 4 字节哨兵字。
               这样既零越界风险，又能真实触发 ThreadX 内核 TX_THREAD_STACK_CHECK 路径。 */
            ULONG used = tx_example_stack_high_water(&g_probe_thread);
            ULONG total = g_probe_thread.tx_thread_stack_size;
            EXAMPLE_ASSERT(total > used + 64u);

            g_controlled_test_active = 1u;
            __asm__ volatile("" ::: "memory");
            *((volatile ULONG *)g_probe_thread.tx_thread_stack_start) = 0xBAD057ACu;

            /* 主动休眠进入 _tx_thread_system_suspend()，内核立即执行栈检查并触发回调。 */
            EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(20u)));
#endif
        }

        EXAMPLE_CHECK(tx_semaphore_put(&g_probe_done_sem));
    }
}

/** @brief 监控线程：统计栈高水位并核验栈错误通知回调已按预期触发。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void monitor_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    /* 等待探针线程完成初始挂起，读取初始栈高水位。 */
    EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(40u)));
    ULONG base_hw = tx_example_stack_high_water(&g_probe_thread);
    ULONG total = g_probe_thread.tx_thread_stack_size;
    EXAMPLE_LOG_INFO(TAG, "probe stack total=%lu baseline_used=%lu free=%lu", total, base_hw,
                     total - base_hw);

    for (;;)
    {
        ++round;

        /* 阶段 1：让探针线程执行多层调用并观测高水位变化。 */
        g_probe_action = 1u;
        EXAMPLE_CHECK(tx_semaphore_put(&g_probe_go_sem));
        EXAMPLE_CHECK(tx_semaphore_get(&g_probe_done_sem, TX_WAIT_FOREVER));
        ULONG after_hw = tx_example_stack_high_water(&g_probe_thread);
        EXAMPLE_ASSERT(after_hw >= base_hw);

        /* 阶段 2：在受控条件下触发 ThreadX 栈哨兵检测回调并验证记录。 */
        ULONG prev_errors = g_stack_error_count;
        g_probe_action = 2u;
        EXAMPLE_CHECK(tx_semaphore_put(&g_probe_go_sem));
        EXAMPLE_CHECK(tx_semaphore_get(&g_probe_done_sem, TX_WAIT_FOREVER));

#ifdef TX_ENABLE_STACK_CHECKING
        EXAMPLE_ASSERT(g_stack_error_count == prev_errors + 1u);
        EXAMPLE_ASSERT(g_stack_error_thread == &g_probe_thread);
#else
        EXAMPLE_UNUSED(prev_errors);
#endif

        ULONG mon_hw = tx_example_stack_high_water(&g_monitor_thread);
        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu probe_hw=%lu/%lu mon_hw=%lu/%lu notify_hits=%lu", round,
                         after_hw, total, mon_hw, g_monitor_thread.tx_thread_stack_size,
                         g_stack_error_count);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(500u)));
    }
}

/** @brief 注册自定义栈溢出通知回调并创建监控与探针线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status;

#ifdef TX_ENABLE_STACK_CHECKING
    /* 覆盖平台默认停机回调，使受控哨兵演练可被捕获记录，同时保留真实溢出停机保护。 */
    status = tx_thread_stack_error_notify(custom_stack_error_handler);
    if (status != TX_SUCCESS)
    {
        return status;
    }
#else
    EXAMPLE_UNUSED(custom_stack_error_handler);
#endif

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

    status = tx_thread_create(&g_probe_thread, "probe", probe_thread_entry, 0u, g_probe_stack,
                              sizeof(g_probe_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_monitor_thread, "monitor", monitor_thread_entry, 0u, g_monitor_stack,
                            sizeof(g_monitor_stack), TX_EX_PRIO_HIGH, TX_EX_PRIO_HIGH,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
