/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief WCH 青稞 M/U 混合态与 PMP 示例：U 态线程经 ECALL 队列向 M 态线程上报计数与时间戳。
 */
#include "tx_example_common.h"
#include "wch_user.h"

#ifndef WCH_USER_MODE
#error "ThreadX/Platform/UserMode requires -DWCH_USER_MODE=ON"
#endif

#define TAG "TX_UMODE"

/* M 态控制块、内核栈与被授权队列均须放在受保护的 M 区静态内存中。 */
static TX_QUEUE g_report_queue;
static ULONG g_report_storage[4 * 2];
static TX_THREAD g_user_thread;
static TX_THREAD g_monitor_thread;

/* 青稞端口要求用户线程的内核栈不少于 2048 B 且 16 字节对齐。 */
static EXAMPLE_STACK_ALIGN UCHAR g_user_kernel_stack[2048];
static EXAMPLE_STACK_ALIGN UCHAR g_monitor_stack[TX_EX_STACK_LARGE];

/* 用户栈放入 .wch_user.bss（PMP 可读写用户数据区），单核 10~12 KiB 与双核均适用。 */
static WCH_USER_DATA UCHAR g_user_stack[512];

/** @brief 授权表下标即 U 态句柄；用户线程只能按授权动作访问对应内核对象。 */
enum
{
    HANDLE_SEND_REPORT = 0u,
    HANDLE_INVALID_TEST = 1u
};

static const wch_user_grant g_user_grants[] = {
    [HANDLE_SEND_REPORT] = {WCH_U_QUEUE_SEND, &g_report_queue},
};

/** @brief U 态线程入口：仅使用 wch_u_* ECALL 接口，不直接触碰内核对象或外设。
 *  @param seed 初始序号。
 *  @details 开启 PMP 后，U 态代码只能执行 .wch_user.text 内指令，避免调用位于 M 区的辅助函数。
 */
static WCH_USER_CODE void user_worker_entry(ULONG seed)
{
    const ULONG period_ticks = TX_TIMER_TICKS_PER_SECOND / 5u;
    ULONG seq = seed;
    ULONG msg[2];

    /* 演示句柄越权拦截：未授权句柄必须被 M 态分发器以 TX_CALLER_ERROR 拒绝。 */
    msg[0] = 0u;
    msg[1] = 0u;
    if (wch_u_queue_send(HANDLE_INVALID_TEST, msg, TX_NO_WAIT) != TX_CALLER_ERROR)
    {
        return;
    }

    for (;;)
    {
        if (wch_u_sleep(period_ticks) != TX_SUCCESS)
        {
            return;
        }
        ++seq;
        msg[0] = seq;
        msg[1] = wch_u_time_get();
        if (wch_u_queue_send(HANDLE_SEND_REPORT, msg, TX_WAIT_FOREVER) != TX_SUCCESS)
        {
            return;
        }
    }
}

/** @brief 保存在 M 区的只读用户线程配置，生命周期须覆盖整个用户线程运行期。 */
static const wch_user_config g_user_cfg = {
    user_worker_entry, 0u,
    g_user_stack,      sizeof(g_user_stack),
    g_user_grants,     (UINT)EXAMPLE_ARRAY_SIZE(g_user_grants),
};

/** @brief M 态监控线程：接收 U 态上报消息、检查用户故障记录并输出运行日志。
 *  @param thread_input 线程参数（未使用）。
 */
static void monitor_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
#ifdef WCH_PMP
    const char *pmp_state = "ON";
#else
    const char *pmp_state = "OFF";
#endif

    EXAMPLE_LOG_INFO(TAG, "M/U mixed-mode monitor ready (PMP=%s)", pmp_state);
    for (;;)
    {
        ULONG msg[2] = {0u, 0u};
        UINT status = tx_queue_receive(&g_report_queue, msg, example_ms_to_ticks(1000u));
        if (status == TX_QUEUE_EMPTY)
        {
            EXAMPLE_LOG_WARN(TAG, "user thread silent (faults=%lu cause=0x%08lX pc=0x%08lX)",
                             (ULONG)wch_user_fault.count, (ULONG)wch_user_fault.cause,
                             (ULONG)wch_user_fault.pc);
            continue;
        }
        EXAMPLE_CHECK(status);
        EXAMPLE_ASSERT(wch_user_fault.count == 0u);

        example_platform_heartbeat(msg[0]);
        EXAMPLE_LOG_INFO(TAG, "seq=%lu u_tick=%lu faults=%lu pmp=%s", msg[0], msg[1],
                         (ULONG)wch_user_fault.count, pmp_state);
    }
}

/** @brief 创建 M 态队列、M 态监控线程与 U 态工作线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(tx_queue_create(&g_report_queue, "u_report", TX_2_ULONG, g_report_storage,
                                  sizeof(g_report_storage)));
    EXAMPLE_CHECK(tx_thread_create(&g_monitor_thread, "m_mon", monitor_thread_entry, 0u,
                                   g_monitor_stack, sizeof(g_monitor_stack), TX_EX_PRIO_HIGH,
                                   TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START));
    return wch_user_thread_create(&g_user_thread, "u_work", &g_user_cfg, g_user_kernel_stack,
                                  sizeof(g_user_kernel_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                                  TX_NO_TIME_SLICE, TX_AUTO_START);
}
