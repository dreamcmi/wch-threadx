/**
 * SPDX-License-Identifier: Apache-2.0
 * @file wch_user.h
 * @brief 青稞 RV32I 静态用户线程与系统调用接口。每个句柄只授权一项操作。
 */
#ifndef WCH_USER_H
#define WCH_USER_H

#include "tx_api.h"
#include <stdint.h>

#ifdef WCH_USER_MODE
/** @brief 用户函数及只读常量必须显式放入可执行区域。 */
#define WCH_USER_CODE __attribute__((section(".wch_user.text"), noinline))
#define WCH_USER_CONST __attribute__((section(".wch_user.rodata")))
/** @brief 用户栈和无初值数据，启动时由 EVT 清零。 */
#define WCH_USER_DATA __attribute__((section(".wch_user.bss"), aligned(16)))

/** @brief 系统调用编号。对象类调用还需通过当前线程的授权表。 */
typedef enum
{
    WCH_U_EXIT,
    WCH_U_SLEEP,
    WCH_U_RELINQUISH,
    WCH_U_TIME_GET,
    WCH_U_SEMAPHORE_GET,
    WCH_U_SEMAPHORE_PUT,
    WCH_U_QUEUE_SEND,
    WCH_U_QUEUE_RECEIVE,
    WCH_U_MUTEX_GET,
    WCH_U_MUTEX_PUT,
    WCH_U_FLAGS_GET,
    WCH_U_FLAGS_SET
} wch_user_service;

/** @brief M 侧静态表中的一个授权项。数组下标即 U 侧句柄。 */
typedef struct
{
    wch_user_service service;
    void *object; /**< 有效期必须覆盖用户线程和所有挂起调用。 */
} wch_user_grant;

/** @brief 保存在 M 区的只读启动参数，每个用户线程必须独占两块栈。 */
typedef struct
{
    void (*entry)(ULONG);
    ULONG input;
    UCHAR *stack;
    ULONG stack_size;
    const wch_user_grant *grants;
    UINT grant_count;
} wch_user_config;

/** @brief M 侧可读的最近一次用户故障。cause 为全一表示用户栈越界。 */
typedef struct
{
    TX_THREAD *thread;
    uint32_t cause;
    uint32_t pc;
    uint32_t address;
    uint32_t sp;
    uint32_t count;
} wch_user_fault_record;

extern volatile wch_user_fault_record wch_user_fault;

/** @brief 从 M 态创建线程。ThreadX 管理 kernel_stack，用户入口只使用 config 中的栈。
 *  @param config 线程整个生命周期内保持有效的配置，含用户入口、栈和授权表。
 *  @return ThreadX 状态码。 */
UINT wch_user_thread_create(TX_THREAD *thread, CHAR *name, const wch_user_config *config,
                            VOID *kernel_stack, ULONG kernel_size, UINT priority, UINT threshold,
                            ULONG time_slice, UINT auto_start);

/** @brief 寄存器调用约定。只有 a0 承载返回值，其余现场由端口恢复。 */
#define WCH_USER_INLINE static inline __attribute__((always_inline))
WCH_USER_INLINE ULONG wch_u_call(ULONG service, ULONG first, ULONG second, ULONG third,
                                 ULONG fourth, ULONG fifth)
{
    register ULONG a0 __asm__("a0") = first;
    register ULONG a1 __asm__("a1") = second;
    register ULONG a2 __asm__("a2") = third;
    register ULONG a3 __asm__("a3") = fourth;
    register ULONG a4 __asm__("a4") = fifth;
    register ULONG a7 __asm__("a7") = service;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a7) : "memory");
    return a0;
}

/** @brief 休眠指定节拍数。 */
WCH_USER_INLINE UINT wch_u_sleep(ULONG ticks)
{
    return wch_u_call(WCH_U_SLEEP, ticks, 0, 0, 0, 0);
}

/** @brief 将执行机会让给同优先级的就绪线程。 */
WCH_USER_INLINE void wch_u_relinquish(void)
{
    (void)wch_u_call(WCH_U_RELINQUISH, 0, 0, 0, 0, 0);
}

/** @brief 读取本核 ThreadX 系统时间。 */
WCH_USER_INLINE ULONG wch_u_time_get(void)
{
    return wch_u_call(WCH_U_TIME_GET, 0, 0, 0, 0, 0);
}

/** @brief 取得信号量，允许阻塞。 */
WCH_USER_INLINE UINT wch_u_semaphore_get(UINT handle, ULONG wait)
{
    return wch_u_call(WCH_U_SEMAPHORE_GET, handle, wait, 0, 0, 0);
}

/** @brief 释放信号量。 */
WCH_USER_INLINE UINT wch_u_semaphore_put(UINT handle)
{
    return wch_u_call(WCH_U_SEMAPHORE_PUT, handle, 0, 0, 0, 0);
}

/** @brief 发送一条消息。缓冲区应包含建队时约定的全部 ULONG。 */
WCH_USER_INLINE UINT wch_u_queue_send(UINT handle, const ULONG *message, ULONG wait)
{
    return wch_u_call(WCH_U_QUEUE_SEND, handle, (ULONG)message, wait, 0, 0);
}

/** @brief 接收一条消息。超时或取消时不改写用户缓冲区。 */
WCH_USER_INLINE UINT wch_u_queue_receive(UINT handle, ULONG *message, ULONG wait)
{
    return wch_u_call(WCH_U_QUEUE_RECEIVE, handle, (ULONG)message, wait, 0, 0);
}

/** @brief 取得互斥锁。 */
WCH_USER_INLINE UINT wch_u_mutex_get(UINT handle, ULONG wait)
{
    return wch_u_call(WCH_U_MUTEX_GET, handle, wait, 0, 0, 0);
}

/** @brief 归还互斥锁。 */
WCH_USER_INLINE UINT wch_u_mutex_put(UINT handle)
{
    return wch_u_call(WCH_U_MUTEX_PUT, handle, 0, 0, 0, 0);
}

/** @brief 按 ThreadX 原有的与、或及清除选项等待事件。 */
WCH_USER_INLINE UINT wch_u_flags_get(UINT handle, ULONG mask, UINT option, ULONG *actual,
                                     ULONG wait)
{
    return wch_u_call(WCH_U_FLAGS_GET, handle, mask, option, (ULONG)actual, wait);
}

/** @brief 设置或清除事件标志。 */
WCH_USER_INLINE UINT wch_u_flags_set(UINT handle, ULONG mask, UINT option)
{
    return wch_u_call(WCH_U_FLAGS_SET, handle, mask, option, 0, 0);
}
#undef WCH_USER_INLINE
#endif
#endif
