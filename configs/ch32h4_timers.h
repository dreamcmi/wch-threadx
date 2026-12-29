/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ch32h4_timers.h
 * @brief 默认使用各核的 SysTick（V3F 用 SysTick0，V5F 用 SysTick1），释放全部 TIM。
 * @details 填 WCH_TIM_SYSTICK（255）使用 SysTick，填 2 至 7 使用基础/通用定时器 TIM2～TIM7。
 *          CMake 的同名显式参数（-DWCH_V3F_TIM / -DWCH_V5F_TIM，支持 auto、systick 或 2～7）优先；
 *          设为 auto 时读取本文件。
 * @warning 使用 SysTick 作为 RTOS 时基时，严禁在内核启动后调用原厂 SDK 的 SysTick 延时函数
 *          （Delay_Init / Delay_Us / Delay_Ms），否则会破坏 SysTick 计数与中断配置。
 *          线程内延时请改用 tx_thread_sleep()。
 */
#ifndef WCH_CH32H4_TIMERS_H
#define WCH_CH32H4_TIMERS_H

/** @brief 选择内核 SysTick 作为 RTOS 时基（V3F 使用 SysTick0，V5F 使用 SysTick1）。 */
#define WCH_TIM_SYSTICK 255

/** @brief V3F 的系统节拍，默认使用 SysTick0（WCH_TIM_SYSTICK）；也可改为 2～7（TIM2～TIM7）。 */
#ifndef WCH_V3F_TIM
#define WCH_V3F_TIM WCH_TIM_SYSTICK
#endif

/** @brief V5F 的系统节拍，默认使用 SysTick1（WCH_TIM_SYSTICK）；也可改为 2～7（TIM2～TIM7）。 */
#ifndef WCH_V5F_TIM
#define WCH_V5F_TIM WCH_TIM_SYSTICK
#endif

#endif
