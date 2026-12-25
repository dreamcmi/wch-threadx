/**
 * SPDX-License-Identifier: Apache-2.0
 * @file tick.c
 * @brief 单核节拍驱动。TIM 写零清更新位，TMR 写一清周期标志，两者不能共用清除方式。
 */
#include "wch_device.h"
#include WCH_CHIP_HEADER
#ifdef WCH_RCC_HEADER
#include WCH_RCC_HEADER
#endif
#include "platform.h"
#include "tx_api.h"
#ifdef WCH_COMPACT_TICK
#include "compact_tick.h"
#else
extern void _tx_timer_interrupt(void);
#endif

_Static_assert(WCH_IRQ_NAME == WCH_IRQ_NUMBER, "IRQ number differs from SDK");
_Static_assert(WCH_TIMER_HZ % TX_TIMER_TICKS_PER_SECOND == 0, "inexact tick");
volatile uint32_t wch_ticks;
volatile uint32_t wch_timer_hz;

/** @brief 普通 CH32 和 CH564 在复位汇编中调用 SystemInit，CH5xx 在这里设时钟。 */
void wch_clock_init(void)
{
#if defined(WCH_SDK_CH569)
    SystemInit(WCH_CLOCK_SOURCE);
    wch_timer_hz = GetSysClock();
#elif defined(WCH_BUS_TMR) && !defined(WCH_SDK_CH564)
    SetSysClock(WCH_CLOCK_SOURCE);
    wch_timer_hz = GetSysClock();
#else
    /* CH564 的 SystemInit 在切换到 PLL 之前更新过一次变量，切换后必须重新读回。 */
    SystemCoreClockUpdate();
    wch_timer_hz = SystemCoreClock;
#endif
    if (wch_timer_hz != WCH_TIMER_HZ)
        wch_panic(0x10);
}

/** @brief 暴露实际编译进镜像的定时器和向量编号，便于离线复核。 */
const uint32_t wch_tick_config[] __attribute__((section(".rodata.wch_tick_config"))) = {
    WCH_TIM, WCH_IRQ_NAME, WCH_TIMER_HZ, TX_TIMER_TICKS_PER_SECOND};

/** @brief 在全局中断关闭时准备计数器，先清外设状态，再开启 PFIC 通道。 */
void wch_tick_init(void)
{
    const uint32_t bank = WCH_IRQ_NUMBER / 32;
    const uint32_t mask = 1u << (WCH_IRQ_NUMBER % 32);
    PFIC->IRER[bank] = mask;
    PFIC->IPRIOR[WCH_IRQ_NUMBER] = 0xE0;
#if defined(WCH_SYSTICK)
    SysTick->CTLR = 0;
    SysTick->CNT = 0;
    SysTick->CNTFG = 0;
    PFIC->IPRR[bank] = mask;
    if (SysTick_Config(WCH_TIMER_HZ / TX_TIMER_TICKS_PER_SECOND))
        wch_panic(0x11);
#elif defined(WCH_BUS_TMR)
    WCH_INTER_EN = 0;
    WCH_CTRL_MOD = RB_TMR_ALL_CLEAR;
    WCH_CNT_END = WCH_TIMER_HZ / TX_TIMER_TICKS_PER_SECOND;
    WCH_INT_FLAG = RB_TMR_IF_CYC_END;
    PFIC->IPRR[bank] = mask;
    PFIC->IENR[bank] = mask;
    WCH_INTER_EN = RB_TMR_IE_CYC_END;
    WCH_CTRL_MOD = RB_TMR_COUNT_EN;
#else
    _Static_assert(WCH_TIMER_HZ % 1000000 == 0 && WCH_TIMER_HZ / 1000000 <= 65536, "prescaler");
    _Static_assert(1000000 % TX_TIMER_TICKS_PER_SECOND == 0 &&
                       1000000 / TX_TIMER_TICKS_PER_SECOND <= 65536,
                   "reload");
    WCH_CLOCK_REG |= WCH_ENABLE;
    (void)WCH_CLOCK_REG;
    WCH_TIMER->CTLR1 = 0;
    WCH_TIMER->DMAINTENR = 0;
    WCH_TIMER->PSC = WCH_TIMER_HZ / 1000000 - 1;
    /* L103、V205、X315 的 TIM4 重装寄存器是 32 位，其余使用原厂 16 位字段。 */
    WCH_RELOAD = 1000000 / TX_TIMER_TICKS_PER_SECOND - 1;
    WCH_TIMER->SWEVGR = TIM_UG;
    WCH_TIMER->INTFR = 0;
    PFIC->IPRR[bank] = mask;
    PFIC->IENR[bank] = mask;
    WCH_TIMER->DMAINTENR = TIM_UIE;
    WCH_TIMER->CTLR1 = TIM_CEN;
#endif
}

/** @brief 仅在真实到期时推进一次节拍，允许 ThreadX 的唤醒在统一中断出口发生。 */
void wch_tick_isr(void)
{
#if defined(WCH_SYSTICK)
    if (!(SysTick->CNTFG & 1u))
        return;
    SysTick->CNTFG = 0;
#elif defined(WCH_BUS_TMR)
    if (!(WCH_INT_FLAG & RB_TMR_IF_CYC_END))
        return;
    WCH_INT_FLAG = RB_TMR_IF_CYC_END;
#else
    if (!(WCH_TIMER->INTFR & TIM_UIF))
        return;
    WCH_TIMER->INTFR = (uint16_t)~TIM_UIF;
#endif
    ++wch_ticks;
#ifdef WCH_COMPACT_TICK
    advance_tick();
#else
    _tx_timer_interrupt();
#endif
}
