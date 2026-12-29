/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example_time.h
 * @brief 毫秒与系统 Tick 换算、防 32 位回绕的时间差及剩余超时计算。
 */
#ifndef EXAMPLE_TIME_H
#define EXAMPLE_TIME_H

#include "tx_api.h"

#ifndef TX_TIMER_TICKS_PER_SECOND
#define TX_TIMER_TICKS_PER_SECOND 1000UL
#endif

/** @brief 将毫秒转换为系统 Tick 数。非零毫秒向上取整并保证至少返回 1 Tick。
 *  @param ms 毫秒数。
 *  @return 对应的系统 Tick 数。
 */
ULONG example_ms_to_ticks(ULONG ms);

/** @brief 将系统 Tick 数换算为毫秒数。
 *  @param ticks 系统 Tick 数。
 *  @return 对应的毫秒数。
 */
ULONG example_ticks_to_ms(ULONG ticks);

/** @brief 计算从 start_tick 到 now_tick 经过的 Tick 数（无符号模运算，安全跨越 32 位回绕）。
 *  @param start_tick 起始 Tick。
 *  @param now_tick 当前 Tick。
 *  @return 经过的 Tick 数（要求实际间隔小于 2^31 Tick）。
 */
ULONG example_ticks_elapsed(ULONG start_tick, ULONG now_tick);

/** @brief 判断从 start_tick 起是否已达到或超过 timeout_ticks。
 *  @param start_tick 起始 Tick。
 *  @param now_tick 当前 Tick。
 *  @param timeout_ticks 超时时长（Tick）。
 *  @return 已超时返回 1，未超时返回 0。
 */
UINT example_timeout_expired(ULONG start_tick, ULONG now_tick, ULONG timeout_ticks);

/** @brief 计算距离超时还剩余多少 Tick；若已超时返回 0。
 *  @param start_tick 起始 Tick。
 *  @param now_tick 当前 Tick。
 *  @param timeout_ticks 总超时时长（Tick）。
 *  @return 剩余 Tick 数，可直接作为阻塞 API 的 wait_option。
 */
ULONG example_timeout_remaining(ULONG start_tick, ULONG now_tick, ULONG timeout_ticks);

/** @brief 将平台高精度计数值差换算为微秒（us）。
 *  @param start_cycle 起始计数值。
 *  @param end_cycle 结束计数值。
 *  @return 经过的微秒数。
 */
ULONG example_cycles_to_us(ULONG start_cycle, ULONG end_cycle);

#endif /* EXAMPLE_TIME_H */
