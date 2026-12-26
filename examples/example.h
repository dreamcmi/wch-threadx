/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.h
 * @brief 示例共用的 M 态 API 状态检查和 ThreadX 线程栈错误通知。
 */
#ifndef WCH_EXAMPLE_H
#define WCH_EXAMPLE_H

#include "tx_api.h"
#include "wch_fault.h"

/** @brief 检查预期成功的 M 态调用，出错时保留状态码和调用位置。
 *  @param status ThreadX 返回值。 */
static inline __attribute__((always_inline)) void example_check(UINT status)
{
    if (status != TX_SUCCESS)
        wch_panic_detail(WCH_FAULT_APP_API, status);
}

/** @brief ThreadX 关中断调用。只记录故障线程地址，不访问其栈，也不等待或打印。
 *  @param thread 触发栈检查的线程控制块，可能与当前线程不同。 */
static void example_stack_error(TX_THREAD *thread)
{
    wch_panic_detail(WCH_FAULT_THREAD_STACK, (uintptr_t)thread);
}

/** @brief 在 tx_application_define 创建首个应用对象前注册本核线程栈错误通知。 */
static inline void example_init(void)
{
    example_check(tx_thread_stack_error_notify(example_stack_error));
}

#endif
