/**
 * SPDX-License-Identifier: Apache-2.0
 * @file tick.c
 * @brief 单核节拍驱动。默认使用内核 SysTick，也支持切换至硬件 TIM/TMR。
 * @details TIM 写零清更新位，TMR 写一清周期标志。V103 的 SysTick 使用 HCLK/8 连续计数。
 *          CH569/CH573 用 CNTFG bit1 确认中断，其余型号用 SR bit0。
 * @warning 使用 SysTick（WCH_SYSTICK）作为 RTOS 时基时，严禁在内核启动后调用原厂 SDK 的 SysTick
 *          延时函数（Delay_Init / Delay_Us / Delay_Ms，CH569 含 mDelayuS / mDelaymS），
 *          否则会破坏 SysTick 寄存器配置导致 RTOS 节拍停振或异常；请改用 tx_thread_sleep()。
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
        wch_panic_detail(WCH_FAULT_CLOCK, wch_timer_hz);
}

/** @brief 暴露实际编译进镜像的定时器和向量编号，便于离线复核。 */
const uint32_t wch_tick_config[] __attribute__((section(".rodata.wch_tick_config"))) = {
    WCH_TIM, WCH_IRQ_NAME, WCH_TIMER_HZ, TX_TIMER_TICKS_PER_SECOND};

#if defined(WCH_SYSTICK_V103)
_Static_assert(WCH_TIMER_HZ % (8u * TX_TIMER_TICKS_PER_SECOND) == 0, "inexact V103 SysTick");
#define V103_PERIOD (WCH_TIMER_HZ / (8u * TX_TIMER_TICKS_PER_SECOND))
/* 只在关中断的初始化和 SysTick 回调中访问，记录下一拍的绝对比较值。 */
static uint64_t v103_deadline;

/** @brief 参照 CH32V103EVT-2.9 的 Interrupt_VTF 例程按字读取 CNT，低字进位时重读。 */
static uint64_t v103_count(void)
{
    const volatile uint32_t *high = (const volatile uint32_t *)(uintptr_t)&SysTick->CNTH0;
    const volatile uint32_t *low = (const volatile uint32_t *)(uintptr_t)&SysTick->CNTL0;
    uint32_t upper, lower;
    do
    {
        upper = *high;
        lower = *low;
    } while (upper != *high);
    return ((uint64_t)upper << 32) | lower;
}

/** @brief 保持 CNT 连续运行，先抬高比较值的最高字节，最后写回它，避免进位时短暂误触发。
 *  @param deadline 以 HCLK/8 为单位的绝对到期值。
 */
static void v103_compare(uint64_t deadline)
{
    v103_deadline = deadline;
    SysTick->CMPHR3 = UINT8_MAX;
    SysTick->CMPLR0 = (uint8_t)deadline;
    SysTick->CMPLR1 = (uint8_t)(deadline >> 8);
    SysTick->CMPLR2 = (uint8_t)(deadline >> 16);
    SysTick->CMPLR3 = (uint8_t)(deadline >> 24);
    SysTick->CMPHR0 = (uint8_t)(deadline >> 32);
    SysTick->CMPHR1 = (uint8_t)(deadline >> 40);
    SysTick->CMPHR2 = (uint8_t)(deadline >> 48);
    SysTick->CMPHR3 = (uint8_t)(deadline >> 56);
}
#endif

#ifdef WCH_TRACE_TIMER
#if defined(WCH_SYSTICK_V103)
/** @brief V103 的 SysTick 按 HCLK/8 连续计数，低 32 位自然回绕。 */
ULONG wch_trace_timestamp(void)
{
    return (ULONG)v103_count();
}
#else
#if defined(WCH_SYSTICK)
#define WCH_TRACE_COUNT SysTick->CNT
#define WCH_TRACE_HZ WCH_TIMER_HZ
#if defined(WCH_SYSTICK_CNTFG)
#define WCH_TRACE_PENDING (SysTick->CNTFG & (1u << 1))
#else
#define WCH_TRACE_PENDING (SysTick->SR & 1u)
#endif
#elif defined(WCH_BUS_TMR)
#define WCH_TRACE_COUNT WCH_COUNT
#define WCH_TRACE_HZ WCH_TIMER_HZ
#define WCH_TRACE_PENDING (WCH_INT_FLAG & RB_TMR_IF_CYC_END)
#else
#define WCH_TRACE_COUNT WCH_COUNT
#define WCH_TRACE_HZ 1000000u
#define WCH_TRACE_PENDING (WCH_TIMER->INTFR & TIM_UIF)
#endif
#include "trace_clock.h"
#endif
#endif

/** @brief 在全局中断关闭时准备计数器，先清外设状态，再开启 PFIC 通道。 */
void wch_tick_init(void)
{
    const uint32_t bank = WCH_IRQ_NUMBER / 32;
    const uint32_t mask = 1u << (WCH_IRQ_NUMBER % 32);
    PFIC->IRER[bank] = mask;
    PFIC->IPRIOR[WCH_IRQ_NUMBER] = 0xE0;
#if defined(WCH_SYSTICK)
#if defined(WCH_SYSTICK_V103)
    SysTick->CTLR = 0;
    SysTick->CNTL0 = 0;
    SysTick->CNTL1 = 0;
    SysTick->CNTL2 = 0;
    SysTick->CNTL3 = 0;
    SysTick->CNTH0 = 0;
    SysTick->CNTH1 = 0;
    SysTick->CNTH2 = 0;
    SysTick->CNTH3 = 0;
    v103_compare(V103_PERIOD - 1u);
    PFIC->IPRR[bank] = mask;
    PFIC->IENR[bank] = mask;
    /* CH32V103 SysTick 固定使用 HCLK/8，无自动重装和 SR 标志，仅 bit0 使能计数。 */
    SysTick->CTLR = 1u;
#elif defined(WCH_SYSTICK_CNTFG)
    SysTick->CTLR = 0;
    SysTick->CNT = 0;
    /* 青稞 V3A（CH569/CH573）CNTFG bit1 为 CNTIF（RW0），bit0 为 SWIE，仅清 bit1。 */
    SysTick->CNTFG &= ~(1u << 1);
    SysTick->CMP = WCH_TIMER_HZ / TX_TIMER_TICKS_PER_SECOND - 1u;
    PFIC->IPRR[bank] = mask;
    PFIC->IENR[bank] = mask;
    SysTick->CTLR = SysTick_CTRL_RELOAD_Msk | SysTick_CTRL_CLKSOURCE_Msk |
                    SysTick_CTRL_TICKINT_Msk | SysTick_CTRL_ENABLE_Msk;
#elif defined(WCH_SYSTICK_SR)
    SysTick->CTLR = 0;
    SysTick->SR = 0;
    SysTick->CNT = 0;
    SysTick->CMP = WCH_TIMER_HZ / TX_TIMER_TICKS_PER_SECOND - 1u;
    PFIC->IPRR[bank] = mask;
    PFIC->IENR[bank] = mask;
    /* bit3=STRE(自动重装), bit2=STCLK(HCLK), bit1=STIE(开中断), bit0=STE(使能计数) */
    SysTick->CTLR = 0x0Fu;
#else
#error "Unknown SysTick variant"
#endif
#elif defined(WCH_BUS_TMR)
#ifdef WCH_USBX_CH587
    /* CH587EVT-1.3 的 highcode_init() 关闭了 TMR0～3，先开启所选节拍定时器。 */
    SYS_ClkCmd((SYS_ClkPeriTypeDef)(CLK_TMR0 + WCH_TIM), ENABLE);
#endif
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
#if defined(WCH_SYSTICK_V103)
    if (v103_count() < v103_deadline)
        return;
    /* 按原比较点推进，避免累计响应延迟。更新 CMP 期间若已错过下一拍，主动补挂中断。
       每次中断只交付一拍，让 ThreadX 正常执行中断退出和调度。 */
    v103_compare(v103_deadline + V103_PERIOD);
    if (v103_count() >= v103_deadline)
        NVIC_SetPendingIRQ(WCH_IRQ_NAME);
#elif defined(WCH_SYSTICK_CNTFG)
    if (!(SysTick->CNTFG & (1u << 1)))
        return;
    SysTick->CNTFG &= ~(1u << 1);
#elif defined(WCH_SYSTICK_SR)
    if (!(SysTick->SR & 1u))
        return;
    SysTick->SR = 0;
#endif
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
