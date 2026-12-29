/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example_common.h
 * @brief 所有 Eclipse ThreadX 全家桶示例共用的总头文件与统一初始化入口声明。
 */
#ifndef EXAMPLE_COMMON_H
#define EXAMPLE_COMMON_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "tx_api.h"
#include "example_platform.h"
#include "example_assert.h"
#include "example_log.h"
#include "example_time.h"

/** @brief 编译期计算静态数组元素个数。 */
#define EXAMPLE_ARRAY_SIZE(arr) (sizeof(arr) / sizeof((arr)[0]))

/** @brief 显式抑制未使用参数告警。 */
#define EXAMPLE_UNUSED(x) ((void)(x))

/** @brief 线程栈 16 字节对齐修饰，满足 RISC-V 与 ARM Cortex-M ABI 要求。 */
#define EXAMPLE_STACK_ALIGN _Alignas(16)

/** @brief 示例全局运行计数，可在无串口单核目标上通过调试器直接观察运行进展。 */
extern volatile ULONG example_count;

/** @brief 每个独立示例必须实现的统一初始化入口。
 *  @details 由平台层的 tx_application_define() 在启动调度前调用，用于初始化所需中间件、
 *           创建内核对象与线程；不同示例使用同一函数名，由构建系统每次仅链接一个示例。
 *  @return TX_SUCCESS 表示初始化成功；返回非零状态码将触发平台停机诊断。
 */
UINT example_init(void);

/** @brief 将常见 ThreadX 状态码转换为可读名称，用于日志输出。
 *  @param status ThreadX API 返回值。
 *  @return 静态常量字符串名称。
 */
const char *example_tx_status_str(UINT status);

#endif /* EXAMPLE_COMMON_H */
