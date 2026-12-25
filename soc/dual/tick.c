/**
 * SPDX-License-Identifier: Apache-2.0
 * @file tick.c
 * @brief CH32H417EVT-1.81 双核节拍驱动。默认使用各核 SysTick（V3F=SysTick0，V5F=SysTick1），
 *        也可切回基础/通用定时器 TIM2～TIM7。
 * @details 使用硬件 TIM 时，时钟使能与分配在 V3F 唤醒 V5F 之前完成，不在两核上同时改 RCC。
 *          使用 SysTick 时，SysTick0->ISR 为双核共享 RW0 状态寄存器（bit0=SysTick0，bit1=SysTick1），
 *          通过单次写入目标位 0、对端位 1 原子清本核标志，避免跨核读改写竞态。
 * @warning 使用 SysTick（WCH_TICK_SYSTICK）作为 RTOS 时基时，严禁在内核启动后调用原厂 SDK 的
 *          Delay_Init / Delay_Us / Delay_Ms，否则会改写 SysTick 寄存器导致 RTOS 节拍停振或异常；
 *          任务内延时请改用 tx_thread_sleep()。
 */
#include "debug.h"
#include "timer_select.h"
#include "platform.h"
#include "tx_api.h"

#ifdef WCH_COMPACT_TICK
#include "compact_tick.h"
#else
extern void _tx_timer_interrupt(void);
#endif
volatile uint32_t wch_ticks;
volatile uint32_t wch_soft_irqs;

/** @brief 配置本核系统节拍源并开启对应中断通道与软件中断。 */
void wch_tick_init(void)
{
#if defined(WCH_TICK_SYSTICK)
    const IRQn_Type irq = WCH_SYSTICK_IRQ;
    if (!HCLKClock || HCLKClock % TX_TIMER_TICKS_PER_SECOND)
        wch_panic_detail(WCH_FAULT_CLOCK, HCLKClock);
    const uint32_t reload = HCLKClock / TX_TIMER_TICKS_PER_SECOND - 1u;
    NVIC_DisableIRQ(irq);
    WCH_SYSTICK_DEV->CTLR = 0;
    SysTick0->ISR = WCH_SYSTICK_ISR_CLEAR;
    WCH_SYSTICK_DEV->CNT = 0;
    WCH_SYSTICK_DEV->CMP = reload;
    NVIC_ClearPendingIRQ(irq);
    NVIC_SetPriority(irq, 0xE0);
    NVIC_EnableIRQ(irq);
    NVIC_ClearPendingIRQ(Software_IRQn);
    NVIC_SetPriority(Software_IRQn, 0);
    NVIC_EnableIRQ(Software_IRQn);
    /* bit3=STRE(自动重装), bit2=STCLK(HCLK), bit1=STIE(开中断), bit0=STE(使能计数) */
    WCH_SYSTICK_DEV->CTLR = 0x0Fu;
#else
    TIM_TypeDef *tim = WCH_TIM_DEVICE;
    const IRQn_Type irq = WCH_TIM_IRQ(WCH_TICK_TIM);
    const uint32_t base = 1000000u;
    if (!HCLKClock || HCLKClock % base || HCLKClock / base > 65536u ||
        base % TX_TIMER_TICKS_PER_SECOND || base / TX_TIMER_TICKS_PER_SECOND > 65536u)
        wch_panic_detail(WCH_FAULT_CLOCK, HCLKClock);
    NVIC_DisableIRQ(irq);
    tim->CTLR1 = 0;
    tim->DMAINTENR = 0;
    tim->PSC = HCLKClock / base - 1;
    tim->ATRLR = base / TX_TIMER_TICKS_PER_SECOND - 1;
    tim->SWEVGR = TIM_UG;
    tim->INTFR = 0;
    NVIC_ClearPendingIRQ(irq);
    NVIC_SetPriority(irq, 0xE0);
    NVIC_EnableIRQ(irq);
    NVIC_ClearPendingIRQ(Software_IRQn);
    NVIC_SetPriority(Software_IRQn, 0);
    NVIC_EnableIRQ(Software_IRQn);
    tim->DMAINTENR = TIM_UIE;
#ifdef WCH_PROFILE_SHIFT
    /* 仅改变首个 1 ms 周期，后续重装值和两个中断的优先级都保持不变。 */
    tim->CNT = 21u;
#endif
    tim->CTLR1 = TIM_CEN;
#endif
}

/** @brief 在完整保存上下文之后调用。优先清除本核时基到期标志。 */
void wch_tick_isr(void)
{
#if defined(WCH_TICK_SYSTICK)
    if (SysTick0->ISR & WCH_SYSTICK_ISR_BIT)
    {
        SysTick0->ISR = WCH_SYSTICK_ISR_CLEAR;
        ++wch_ticks;
#ifdef WCH_COMPACT_TICK
        advance_tick();
#else
        _tx_timer_interrupt();
#endif
    }
#else
    if (WCH_TIM_DEVICE->INTFR & TIM_UIF)
    {
        WCH_TIM_DEVICE->INTFR = (uint16_t)~TIM_UIF;
        ++wch_ticks;
#ifdef WCH_COMPACT_TICK
        advance_tick();
#else
        _tx_timer_interrupt();
#endif
    }
#endif
}

/** @brief 软件中断探针独立于主动让出路径。 */
void wch_sw_isr(void)
{
    NVIC_ClearPendingIRQ(Software_IRQn);
    ++wch_soft_irqs;
}
