/**
 * SPDX-License-Identifier: Apache-2.0
 * @file platform.h
 * @brief H417 端口的板级诊断与 AMP 接口。
 */
#ifndef H417_PLATFORM_H
#define H417_PLATFORM_H
#include <stdint.h>

/** @brief 本核收到的硬件节拍数。自然回绕，不受 tx_time_set 调时影响。 */
extern volatile uint32_t wch_ticks;

/** @brief 停止本核并保留故障现场。 @param code 故障码。 */
void wch_panic(unsigned code) __attribute__((noreturn));
/** @brief 输出简短的串口事件。 @param event 事件名称。 @param value 关联计数。 */
void wch_log(const char *event, uint32_t value);
/** @brief V3F 在唤醒 V5F 之前初始化共享内存与 IPC 硬件。 */
void amp_init(void);
/** @brief 非阻塞交换一轮消息。 @return 已确认的对端序号。 */
uint32_t amp_poll(void);
/** @brief 安装并启动系统时基。 */
void wch_tick_init(void);
#endif
