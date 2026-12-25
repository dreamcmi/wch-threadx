/**
 * SPDX-License-Identifier: Apache-2.0
 * @file timer_select.h
 * @brief CH32H417EVT-1.81 双核时基选择，默认使用 SysTick0/SysTick1，也支持切回 TIM2～TIM7。
 * @details 在 CMake 或 MRS3 中为所有镜像的 C 与汇编统一设置两个编号。
 * @warning 当任一核选用 WCH_TIM_SYSTICK（255）时，严禁在内核启动后调用原厂 SDK 的
 *          Delay_Init / Delay_Us / Delay_Ms，否则会改写 SysTick 寄存器导致 RTOS 时基失效。
 */
#ifndef H417_TIMER_SELECT_H
#define H417_TIMER_SELECT_H
#include "wch_timers.h"
#if (WCH_V3F_TIM != WCH_TIM_SYSTICK && (WCH_V3F_TIM < 2 || WCH_V3F_TIM > 7)) ||                    \
    (WCH_V5F_TIM != WCH_TIM_SYSTICK && (WCH_V5F_TIM < 2 || WCH_V5F_TIM > 7))
#error "H417 tick requires WCH_TIM_SYSTICK (255) or TIM2..TIM7"
#endif
#if Run_Core == 2 && WCH_V3F_TIM != WCH_TIM_SYSTICK && WCH_V3F_TIM == WCH_V5F_TIM
#error "AMP timer conflict"
#endif
#if (defined(WCH_PROFILE) || defined(WCH_ECALL_TIMING)) &&                                         \
    (WCH_V3F_TIM == WCH_TIM_SYSTICK || WCH_V5F_TIM == WCH_TIM_SYSTICK)
#error "WCH_PROFILE / WCH_ECALL_TIMING uses SysTick as cycle counter; select TIM2..TIM7"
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
#if WCH_TICK_TIM == WCH_TIM_SYSTICK
#define WCH_TICK_SYSTICK 1
#ifdef Core_V3F
#define WCH_SYSTICK_ID 0u
#define WCH_SYSTICK_DEV SysTick0
#define WCH_SYSTICK_IRQ SysTick0_IRQn
#define WCH_SYSTICK_ISR_BIT (1u << 0)
/* SysTick0->ISR 为双核共享 RW0 寄存器：清 bit0 时写 bit1=1 避免干扰 V5F 的 SysTick1 标志。 */
#define WCH_SYSTICK_ISR_CLEAR (1u << 1)
#define WCH_TICK_HANDLER SysTick0_Handler
#else
#define WCH_SYSTICK_ID 1u
#define WCH_SYSTICK_DEV SysTick1
#define WCH_SYSTICK_IRQ SysTick1_IRQn
#define WCH_SYSTICK_ISR_BIT (1u << 1)
/* SysTick0->ISR 为双核共享 RW0 寄存器：清 bit1 时写 bit0=1 避免干扰 V3F 的 SysTick0 标志。 */
#define WCH_SYSTICK_ISR_CLEAR (1u << 0)
#define WCH_TICK_HANDLER SysTick1_Handler
#endif
#else
#define WCH_TIM_HANDLER WCH_TIM_SYM(TIM, WCH_TICK_TIM, _IRQHandler)
#define WCH_TIM_DEVICE WCH_TIM_SYM(TIM, WCH_TICK_TIM, )
#define WCH_TICK_HANDLER WCH_TIM_HANDLER
#endif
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
