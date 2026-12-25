/**
 * SPDX-License-Identifier: Apache-2.0
 * @file wch_timers.h
 * @brief H417 内核节拍配置。默认占用基础定时器，保留通用与高级定时器。
 * @details 填写 2 至 7 的十进制编号。CMake 的同名显式参数优先，设为 auto 时读取本文件。
 */
#ifndef WCH_TIMERS_H
#define WCH_TIMERS_H

/** @brief V3F 的系统节拍，默认使用基础定时器 TIM6。 */
#ifndef WCH_V3F_TIM
#define WCH_V3F_TIM 6
#endif

/** @brief V5F 的系统节拍，默认使用基础定时器 TIM7。 */
#ifndef WCH_V5F_TIM
#define WCH_V5F_TIM 7
#endif

#endif
