/**
 * SPDX-License-Identifier: Apache-2.0
 * @file tick.c
 * @brief CH32H417EVT-1.81 基础定时器驱动。每核拥有独立更新标志和中断向量。
 * @details 时钟使能与分配在 V3F 唤醒 V5F 之前完成，不在两核上同时改 RCC。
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

/** @brief 用 HCLK 配出 1 MHz 计数基准，再按内核节拍设置更新周期。 */
void wch_tick_init(void)
{
    TIM_TypeDef *tim = WCH_TIM_DEVICE;
    const IRQn_Type irq = WCH_TIM_IRQ(WCH_TICK_TIM);
    const uint32_t base = 1000000u;
    if (!HCLKClock || HCLKClock % base || HCLKClock / base > 65536u ||
        base % TX_TIMER_TICKS_PER_SECOND || base / TX_TIMER_TICKS_PER_SECOND > 65536u)
        wch_panic(0x10);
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
}

/** @brief 在完整保存上下文之后调用。优先清除本定时器更新标志。 */
void wch_tick_isr(void)
{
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
}

/** @brief 软件中断探针独立于主动让出路径。 */
void wch_sw_isr(void)
{
    NVIC_ClearPendingIRQ(Software_IRQn);
    ++wch_soft_irqs;
}
