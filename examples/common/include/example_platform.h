/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example_platform.h
 * @brief 示例平台抽象层接口。应用层通过本接口与具体芯片及板级硬件解耦。
 * @details 本仓库默认由 examples/platform/wch/ 提供 WCH 青稞 RISC-V 实现；
 *          移植到 ARM Cortex-M（如 STM32CubeMX 工程）时，仅需实现本头声明的少量钩子函数。
 */
#ifndef EXAMPLE_PLATFORM_H
#define EXAMPLE_PLATFORM_H

#include <stddef.h>
#include <stdint.h>
#include "tx_api.h"

/** @brief 平台测试用软中断回调函数原型，在真实中断上下文中被调用。 */
typedef void (*example_irq_handler_t)(void);

/** @brief 平台示例层早期初始化，由 tx_application_define 在调用 example_init 之前执行。 */
void example_platform_init(void);

/** @brief 向控制台（串口或调试环形缓冲）输出单个字符。
 *  @param ch 待输出字符。
 */
void example_platform_putc(char ch);

/** @brief 向控制台输出以 '\0' 结尾的字符串。
 *  @param str 待输出字符串，允许为 NULL（忽略）。
 */
void example_platform_puts(const char *str);

/** @brief 获取高精度单调递增计数值（用于微秒级/周期级性能测量）。
 *  @return 低 32 位自然回绕计数值。
 */
ULONG example_platform_cycle_get(void);

/** @brief 获取 example_platform_cycle_get() 对应的计数器频率（Hz）。
 *  @return 计数频率（Hz），恒大于 0。
 */
ULONG example_platform_cycle_freq_hz(void);

/** @brief 注册并使能平台软件中断回调，用于演示真实 ISR 与线程交互。
 *  @param handler 中断服务回调，不得阻塞，调用允许在 ISR 使用的 ThreadX API 时须传 TX_NO_WAIT。
 *  @return TX_SUCCESS 表示注册成功；TX_FEATURE_NOT_ENABLED 表示构建未启用软中断向量。
 */
UINT example_platform_irq_register(example_irq_handler_t handler);

/** @brief 触发一次平台软件中断，进入已注册的回调。 */
void example_platform_irq_trigger(void);

/** @brief 禁用平台软件中断并注销回调。 */
void example_platform_irq_disable(void);

/** @brief 发生不可恢复错误时记录状态码并停机，供调试器或故障现场定位。
 *  @param code 触发停机的状态码或故障码。
 */
_Noreturn void example_platform_abort(UINT code);

/** @brief 获取 ThreadX 传入 tx_application_define 的首个空闲内存地址。
 *  @return 空闲内存首地址。
 */
void *example_platform_unused_memory(void);

/** @brief 更新全局运行进度计数，并在双核 AMP 模式下顺带推进核间心跳。
 *  @param value 最新进度计数值。
 */
void example_platform_heartbeat(ULONG value);

/** @brief 供平台应用入口保存 first_unused_memory 的内部绑定接口。
 *  @param ptr tx_application_define 收到的空闲内存指针。
 */
void example_platform_set_unused_memory(void *ptr);

#endif /* EXAMPLE_PLATFORM_H */
