/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example_platform_wch.c
 * @brief WCH 青稞 RISC-V 单核/双核平台适配实现（日志输出、高精度计时、PFIC 软中断与故障停机）。
 */
#include "example_common.h"
#include "wch_fault.h"

#if defined(Core_V3F) || defined(Core_V5F)
#include "debug.h"
#include "timer_select.h"
#include "platform.h"
#define WCH_EXAMPLE_DUAL 1
#if !defined(WCH_H4_NO_UART) && ((defined(Core_V3F) && Run_Core != Run_Core_V5F) ||                \
                                 (defined(Core_V5F) && Run_Core == Run_Core_V5F))
#define WCH_EXAMPLE_HAS_UART 1
#endif
#else
#include "wch_device.h"
#include WCH_CHIP_HEADER
#include "platform.h"
#define WCH_EXAMPLE_DUAL 0
#endif

/* 单核默认不占用具体串口引脚，将日志写入静态环形缓冲区供调试器查看；小容量芯片收紧尺寸。 */
#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 4)
#define EXAMPLE_LOG_RING_SIZE 64u
#elif defined(WCH_RAM_KB) && (WCH_RAM_KB <= 16)
#define EXAMPLE_LOG_RING_SIZE 128u
#else
#define EXAMPLE_LOG_RING_SIZE 512u
#endif

/** @brief 调试器可直接查看最近输出的文本日志（无串口单核目标同样可见）。 */
volatile char example_log_ring[EXAMPLE_LOG_RING_SIZE];
volatile ULONG example_log_head = 0u;

#ifdef WCH_EXAMPLE_SWI
/* PFIC 中断号 14 为青稞架构统一软件中断（SW_Handler），用于演示真实硬件中断上下文。 */
#define WCH_SWI_IRQ_NUM 14u
static example_irq_handler_t volatile g_swi_handler = NULL;

/** @brief 由 example_swi_vector.S 经 WCH_THREADX_IRQ 统一汇编入口调用的 C 回调。 */
void example_platform_swi_isr(void)
{
    PFIC->IPRR[0] = (1u << WCH_SWI_IRQ_NUM);
    example_irq_handler_t handler = g_swi_handler;
    if (handler != NULL)
    {
        handler();
    }
}
#endif

void example_platform_init(void)
{
}

void example_platform_putc(char ch)
{
    example_log_ring[example_log_head % EXAMPLE_LOG_RING_SIZE] = ch;
    example_log_head++;

#if defined(WCH_EXAMPLE_HAS_UART)
    USART_TypeDef *uart = USART2;
    for (unsigned i = 0u; i < 1000000u; ++i)
    {
        if (USART_GetFlagStatus(uart, USART_FLAG_TXE) == SET)
        {
            USART_SendData(uart, (uint8_t)ch);
            return;
        }
    }
#endif
}

ULONG example_platform_cycle_freq_hz(void)
{
#if WCH_EXAMPLE_DUAL
#ifdef WCH_TICK_SYSTICK
    return HCLKClock ? HCLKClock : 100000000u;
#else
    return 1000000u;
#endif
#else
#if defined(WCH_SYSTICK_V103)
    return WCH_TIMER_HZ / 8u;
#elif defined(WCH_SYSTICK) || defined(WCH_BUS_TMR)
    return WCH_TIMER_HZ;
#else
    return 1000000u;
#endif
#endif
}

#ifndef WCH_SYSTICK_V103
/** @brief 只读本核计数器的到期标志，留给节拍中断确认和清除。 */
static inline ULONG tick_pending(void)
{
#if defined(WCH_TICK_SYSTICK)
    return SysTick0->ISR & WCH_SYSTICK_ISR_BIT;
#elif WCH_EXAMPLE_DUAL
    return WCH_TIM_DEVICE->INTFR & TIM_UIF;
#elif defined(WCH_SYSTICK_CNTFG)
    return SysTick->CNTFG & (1u << 1);
#elif defined(WCH_SYSTICK)
    return SysTick->SR & 1u;
#elif defined(WCH_BUS_TMR)
    return WCH_INT_FLAG & RB_TMR_IF_CYC_END;
#else
    return WCH_TIMER->INTFR & TIM_UIF;
#endif
}
#endif

ULONG example_platform_cycle_get(void)
{
#if defined(WCH_SYSTICK_V103)
    const volatile uint32_t *low = (const volatile uint32_t *)(uintptr_t)&SysTick->CNTL0;
    return *low;
#else
    const ULONG period = example_platform_cycle_freq_hz() / TX_TIMER_TICKS_PER_SECOND;
    ULONG ticks, pending, count;
    do
    {
        ticks = wch_ticks;
        pending = tick_pending();
#if defined(WCH_TICK_SYSTICK)
        count = (ULONG)WCH_SYSTICK_DEV->CNT;
#elif WCH_EXAMPLE_DUAL
        count = (ULONG)WCH_TIM_DEVICE->CNT;
#elif defined(WCH_SYSTICK)
        count = (ULONG)SysTick->CNT;
#else
        count = (ULONG)WCH_COUNT;
#endif
        /* 重装或节拍交付跨过采样点时重读。中断尚未交付时计入已开始的新一拍。 */
    } while (pending != tick_pending() || ticks != wch_ticks);
    return (ticks + (pending != 0u)) * period + count;
#endif
}

#ifdef WCH_EXAMPLE_SWI
UINT example_platform_irq_register(example_irq_handler_t handler)
{
    if (handler == NULL)
    {
        return TX_PTR_ERROR;
    }
    const uint32_t mask = (1u << WCH_SWI_IRQ_NUM);
    PFIC->IRER[0] = mask;
    g_swi_handler = handler;
    PFIC->IPRIOR[WCH_SWI_IRQ_NUM] = 0xE0u;
    PFIC->IPRR[0] = mask;
    PFIC->IENR[0] = mask;
    return TX_SUCCESS;
}

void example_platform_irq_trigger(void)
{
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    PFIC->IPSR[0] = (1u << WCH_SWI_IRQ_NUM);
}

void example_platform_irq_disable(void)
{
    const uint32_t mask = (1u << WCH_SWI_IRQ_NUM);
    PFIC->IRER[0] = mask;
    PFIC->IPRR[0] = mask;
    g_swi_handler = NULL;
}
#endif

_Noreturn void example_platform_abort(UINT code)
{
    wch_panic_detail(WCH_FAULT_APP_API, code);
}

void example_platform_heartbeat(ULONG value)
{
    example_count = value;
#if defined(WCH_AMP)
    (void)amp_poll();
#endif
}
