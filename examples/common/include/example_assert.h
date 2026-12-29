/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example_assert.h
 * @brief 示例统一的 API 返回值检查与运行时断言宏。
 */
#ifndef EXAMPLE_ASSERT_H
#define EXAMPLE_ASSERT_H

#include "tx_api.h"

/** @brief 断言或 API 检查失败处理函数：打印文件、行号与状态码后交由平台停机。
 *  @param file 失败所在源文件名。
 *  @param line 失败所在行号。
 *  @param expr 失败的表达式文本。
 *  @param status 实际状态码或错误码。
 */
_Noreturn void example_assert_fail(const char *file, int line, const char *expr, UINT status);

/** @brief 校验预期返回成功（0，适用于 TX/FX/LX/NX/UX_SUCCESS）的官方 API 调用。 */
#define EXAMPLE_CHECK(call)                                                                        \
    do                                                                                             \
    {                                                                                              \
        UINT _ex_status = (UINT)(call);                                                            \
        if (_ex_status != 0u)                                                                      \
        {                                                                                          \
            example_assert_fail(__FILE__, __LINE__, #call, _ex_status);                            \
        }                                                                                          \
    } while (0)

/** @brief 校验 API 返回值与期望状态码完全一致（常用于验证超时、队列满等预期分支）。 */
#define EXAMPLE_CHECK_STATUS(actual, expected)                                                     \
    do                                                                                             \
    {                                                                                              \
        UINT _ex_actual = (UINT)(actual);                                                          \
        if (_ex_actual != (UINT)(expected))                                                        \
        {                                                                                          \
            example_assert_fail(__FILE__, __LINE__, #actual " == " #expected, _ex_actual);         \
        }                                                                                          \
    } while (0)

/** @brief 校验运行期不变量；条件为假时触发故障停机。 */
#define EXAMPLE_ASSERT(cond)                                                                       \
    do                                                                                             \
    {                                                                                              \
        if (!(cond))                                                                               \
        {                                                                                          \
            example_assert_fail(__FILE__, __LINE__, #cond, 0xFFu);                                 \
        }                                                                                          \
    } while (0)

#endif /* EXAMPLE_ASSERT_H */
