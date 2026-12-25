/**
 * SPDX-License-Identifier: Apache-2.0
 * @file platform.h
 * @brief 单核板启动和故障信息，调试器可直接读取。
 */
#ifndef WCH_SINGLE_PLATFORM_H
#define WCH_SINGLE_PLATFORM_H
#include <stdint.h>
#include "wch_fault.h"

/** @brief 故障码非零时停止调度，保留板上第一个错误。 */
extern volatile uint32_t wch_fault;
extern volatile uint32_t wch_fault_mepc;
extern volatile uint32_t wch_fault_mcause;
extern volatile uint32_t wch_ticks;
/** @brief 开启原厂时钟并核对外设输入频率，进入内核之前调用。 */
void wch_clock_init(void);
#endif
