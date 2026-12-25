/**
 * SPDX-License-Identifier: Apache-2.0
 * @file timer_select.h
 * @brief CH32H417EVT-1.81 时基选择，优先保留带捕获、比较和 PWM 的定时器。
 * @details 在 CMake 或 MRS3 中为所有镜像的 C 与汇编统一设置两个编号。
 */
#ifndef H417_TIMER_SELECT_H
#define H417_TIMER_SELECT_H
#include "wch_timers.h"
#if WCH_V3F_TIM < 2 || WCH_V3F_TIM > 7 || WCH_V5F_TIM < 2 || WCH_V5F_TIM > 7
#error "H417 tick requires TIM2..TIM7"
#endif
#if Run_Core == 2 && WCH_V3F_TIM == WCH_V5F_TIM
#error "AMP timer conflict"
#endif
#if defined(Core_V3F) == defined(Core_V5F)
#error "Select exactly one H417 CPU"
#endif
#ifdef Core_V3F
#define WCH_TICK_TIM WCH_V3F_TIM
#else
#define WCH_TICK_TIM WCH_V5F_TIM
#endif
#define WCH_TIM_SYM_(prefix, n, suffix) prefix##n##suffix
#define WCH_TIM_SYM(prefix, n, suffix) WCH_TIM_SYM_(prefix, n, suffix)
#define WCH_TIM_IRQ(n) WCH_TIM_SYM(TIM, n, _IRQn)
#define WCH_TIM_CLOCK(n) WCH_TIM_SYM(RCC_HB1Periph_TIM, n, )
#define WCH_TIM_HANDLER WCH_TIM_SYM(TIM, WCH_TICK_TIM, _IRQHandler)
#define WCH_TIM_DEVICE WCH_TIM_SYM(TIM, WCH_TICK_TIM, )
#ifdef WCH_API_TESTS
#if WCH_TEST_V3F_TIM < 2 || WCH_TEST_V3F_TIM > 7 || WCH_TEST_V5F_TIM < 2 || WCH_TEST_V5F_TIM > 7
#error "Invalid peripheral IRQ test timer"
#endif
#if WCH_TEST_V3F_TIM == WCH_TEST_V5F_TIM || WCH_TEST_V3F_TIM == WCH_V3F_TIM ||                     \
    WCH_TEST_V3F_TIM == WCH_V5F_TIM || WCH_TEST_V5F_TIM == WCH_V3F_TIM ||                          \
    WCH_TEST_V5F_TIM == WCH_V5F_TIM
#error "Peripheral IRQ test timer conflict"
#endif
#ifdef Core_V3F
#define WCH_TEST_TIM WCH_TEST_V3F_TIM
#else
#define WCH_TEST_TIM WCH_TEST_V5F_TIM
#endif
#endif
#endif
