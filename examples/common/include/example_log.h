/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example_log.h
 * @brief 轻量级分级日志与十六进制转储接口（不依赖重型 printf 浮点格式化，适配小容量 MCU）。
 */
#ifndef EXAMPLE_LOG_H
#define EXAMPLE_LOG_H

#include <stddef.h>

/** @brief 输出一条带时间戳、级别与模块标签的日志行。
 *  @param level 日志级别短串（如 "I"、"W"、"E"）。
 *  @param tag 模块或示例标签。
 *  @param fmt 精简格式串，支持 %s %c %d %u %ld %lu %x %X %lx %lX %02x %08lx %p %%。
 *  @details 仅在线程上下文或关中断的故障处理中调用，避免在普通 ISR 中输出长日志。
 */
void example_log_write(const char *level, const char *tag, const char *fmt, ...);

/** @brief 以 16 字节每行的格式打印缓冲区十六进制内容。
 *  @param tag 模块标签。
 *  @param data 数据首地址。
 *  @param len 数据字节数。
 */
void example_log_hex(const char *tag, const void *data, size_t len);

#define EXAMPLE_LOG_INFO(tag, fmt, ...) example_log_write("I", (tag), (fmt), ##__VA_ARGS__)
#define EXAMPLE_LOG_WARN(tag, fmt, ...) example_log_write("W", (tag), (fmt), ##__VA_ARGS__)
#define EXAMPLE_LOG_ERR(tag, fmt, ...) example_log_write("E", (tag), (fmt), ##__VA_ARGS__)

#endif /* EXAMPLE_LOG_H */
