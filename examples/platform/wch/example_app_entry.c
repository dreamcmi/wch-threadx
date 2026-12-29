/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example_app_entry.c
 * @brief WCH 平台统一的 tx_application_define() 入口：完成栈检查注册后调用当前示例的
 * example_init()。
 */
#include "example_common.h"
#include "wch_fault.h"

/** @brief 默认线程栈溢出回调：关中断状态下记录故障线程控制块并停机。
 *  @param thread 触发栈检查失败的线程控制块指针。
 */
static void example_default_stack_error(TX_THREAD *thread)
{
    wch_panic_detail(WCH_FAULT_THREAD_STACK, (uintptr_t)thread);
}

/** @brief ThreadX 内核初始化后自动调用的唯一应用入口。
 *  @param first_unused_memory 链接脚本划定的 ThreadX 空闲内存首地址。
 */
void tx_application_define(void *first_unused_memory)
{
    example_platform_set_unused_memory(first_unused_memory);
    example_platform_init();
#ifdef TX_ENABLE_STACK_CHECKING
    EXAMPLE_CHECK(tx_thread_stack_error_notify(example_default_stack_error));
#else
    EXAMPLE_UNUSED(example_default_stack_error);
#endif
    EXAMPLE_CHECK(example_init());
}
