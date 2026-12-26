/**
 * SPDX-License-Identifier: Apache-2.0
 * @file boot.c
 * @brief H415、H416、H417 双核引导与诊断。使用 CH32H417EVT-1.81 的 GPIO_Toggle 时钟。
 */
#include "debug.h"
#include "firmware_versions.h"
#include "../image_id.h"
#include "timer_select.h"
#include "platform.h"
#include "tx_api.h"
#ifdef WCH_PROFILE
#include "profile.h"
#endif

volatile struct
{
    unsigned code;
    uint32_t pc;
    uint32_t cause;
    uint32_t status;
} wch_fault;
volatile uint32_t wch_fault_caller;
volatile uint32_t wch_fault_detail;

/** @brief 默认停机钩子不做任何外设操作，产品代码可定义同名强符号接管复位或保护动作。 */
__attribute__((weak)) void wch_panic_hook(unsigned code, uint32_t detail)
{
    (void)code;
    (void)detail;
}

/** @brief 关闭中断、保存故障现场及调用方地址，执行可选钩子后停核。 */
static void __attribute__((noreturn)) panic_halt(unsigned code, uint32_t detail, uintptr_t caller)
{
    __asm__ volatile("csrci mstatus, 8" ::: "memory");
    wch_fault_caller = (uint32_t)caller;
    wch_fault_detail = detail;
    wch_fault.code = code;
    __asm__ volatile("csrr %0, mepc" : "=r"(wch_fault.pc));
    __asm__ volatile("csrr %0, mcause" : "=r"(wch_fault.cause));
    __asm__ volatile("csrr %0, mstatus" : "=r"(wch_fault.status));
    wch_panic_hook(code, detail);
    for (;;)
        __asm__ volatile("nop");
}

/** @brief 关闭中断并保存故障现场。 @param code 分类故障码。 */
void wch_panic(unsigned code)
{
    panic_halt(code, 0u, (uintptr_t)__builtin_return_address(0));
}

/** @brief 关闭中断并保存故障码、附加状态值与调用方地址。 */
void wch_panic_detail(unsigned code, uint32_t detail)
{
    panic_halt(code, detail, (uintptr_t)__builtin_return_address(0));
}

#ifndef WCH_USER_MODE
/** @brief 记录异常信息供 GDB 查看，禁止在故障中尝试打印或继续调度。 */
void HardFault_Handler(void)
{
    wch_panic(WCH_FAULT_HARDFAULT);
}
#endif

#ifdef WCH_H4_NO_UART
/* 其他封装不假定 PA2、调试串口或 LED 的接线，调试器可以直接读出最近一条消息。 */
#define WCH_NAME_INNER(x) #x
#define WCH_NAME(x) WCH_NAME_INNER(x)
const char *volatile wch_last_event;
volatile uint32_t wch_last_value;

/** @brief 各核各自保存静态事件名和数值。调试器暂停目标后读取。 */
void wch_log(const char *event, uint32_t value)
{
    wch_last_event = event;
    wch_last_value = value;
}
#else
/* 示例用板上的 PA2 发日志。双核同时运行时，只有 V3F 能写这个串口。 */
#if defined(WCH_EXAMPLE) && ((defined(Core_V3F) && Run_Core != Run_Core_V5F) ||                    \
                             (defined(Core_V5F) && Run_Core == Run_Core_V5F))
#define WCH_CONSOLE_OWNER
/** @brief 使用 CH32H417EVT-1.81 的 USART2 发送功能，保留 PA3 给应用。 */
static void console_init(void)
{
    GPIO_InitTypeDef pin = {0};
    GPIO_PinAFConfig(GPIOA, GPIO_PinSource2, GPIO_AF7);
    pin.GPIO_Speed = GPIO_Speed_Very_High;
    pin.GPIO_Mode = GPIO_Mode_AF_PP;
    pin.GPIO_Pin = GPIO_Pin_2;
    GPIO_Init(GPIOA, &pin);

    USART_InitTypeDef serial = {0};
    serial.USART_BaudRate = 115200;
    serial.USART_WordLength = USART_WordLength_8b;
    serial.USART_StopBits = USART_StopBits_1;
    serial.USART_Parity = USART_Parity_No;
    serial.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    serial.USART_Mode = USART_Mode_Tx;
    USART_Init(USART2, &serial);
    USART_Cmd(USART2, ENABLE);
}
#endif

#if !defined(WCH_PROFILE) && (!defined(WCH_EXAMPLE) || defined(WCH_CONSOLE_OWNER))
/** @brief 发送一字节，设定有限轮询次数以避免串口故障造成永久等待。 */
static void put_byte(char c)
{
#ifdef WCH_CONSOLE_OWNER
    USART_TypeDef *uart = USART2;
#elif defined(Core_V3F)
    USART_TypeDef *uart = USART1;
#else
    USART_TypeDef *uart = USART8;
#endif
    for (unsigned i = 0; i < 1000000; ++i)
    {
        if (USART_GetFlagStatus(uart, USART_FLAG_TXE) == SET)
        {
            USART_SendData(uart, (uint8_t)c);
            return;
        }
    }
    wch_panic(WCH_FAULT_CONSOLE);
}

/** @brief 以核编号、事件名和八位十六进制数输出一行诊断信息。 */
void wch_log(const char *event, uint32_t value)
{
#ifdef Core_V3F
    put_byte('3');
#else
    put_byte('5');
#endif
    put_byte(' ');
    while (*event)
        put_byte(*event++);
    put_byte(' ');
    for (int shift = 28; shift >= 0; shift -= 4)
        put_byte("0123456789ABCDEF"[(value >> shift) & 15]);
    put_byte('\r');
    put_byte('\n');
}
#else
/** @brief 计时期间或串口由另一核使用时跳过输出，仍保留版本字符串供校验。 */
void wch_log(const char *event, uint32_t value)
{
    __asm__ volatile("" : : "r"(event), "r"(value));
}
#endif
#endif

/** @brief 在 V3F 一次性分配所有启用的硬件定时器，避免双核同时读改写 HB1 时钟。 */
#ifdef Core_V3F
static void route_timers(void)
{
#if Run_Core != Run_Core_V5F
#if WCH_V3F_TIM != WCH_TIM_SYSTICK
    RCC_HB1PeriphClockCmd(WCH_TIM_CLOCK(WCH_V3F_TIM), ENABLE);
    NVIC_SetAllocateIRQ(WCH_TIM_IRQ(WCH_V3F_TIM), Core_ID_V3F);
#endif
#ifdef WCH_API_TESTS
    RCC_HB1PeriphClockCmd(WCH_TIM_CLOCK(WCH_TEST_V3F_TIM), ENABLE);
    NVIC_SetAllocateIRQ(WCH_TIM_IRQ(WCH_TEST_V3F_TIM), Core_ID_V3F);
#endif
#endif
#if Run_Core != Run_Core_V3F
#if WCH_V5F_TIM != WCH_TIM_SYSTICK
    RCC_HB1PeriphClockCmd(WCH_TIM_CLOCK(WCH_V5F_TIM), ENABLE);
    NVIC_SetAllocateIRQ(WCH_TIM_IRQ(WCH_V5F_TIM), Core_ID_V5F);
#endif
#ifdef WCH_API_TESTS
    RCC_HB1PeriphClockCmd(WCH_TIM_CLOCK(WCH_TEST_V5F_TIM), ENABLE);
    NVIC_SetAllocateIRQ(WCH_TIM_IRQ(WCH_TEST_V5F_TIM), Core_ID_V5F);
#endif
#endif
}
#endif

/** @brief 复位后的板级入口，V5F 模式仍依赖 V3F 引导。 */
int main(void)
{
    /* 软件帧接管压栈。首版屏蔽硬件抢占嵌套，保持普通中断及异常入口可预测。 */
    __asm__ volatile("csrci mstatus, 8\ncsrw 0x804, zero" ::: "memory");
#ifdef WCH_USER_MODE
    /* 软件栈约定 M 态的 mscratch 为零，用户线程切入前才指向内核栈。 */
    __asm__ volatile("csrw mscratch, zero" ::: "memory");
#endif
#ifdef Core_V3F
    SystemInit();
    route_timers();
#if !defined(WCH_H4_NO_UART) && (defined(WCH_PROFILE) || defined(WCH_EXAMPLE))
    RCC_HB2PeriphClockCmd(RCC_HB2Periph_AFIO | RCC_HB2Periph_GPIOA, ENABLE);
    RCC_HB1PeriphClockCmd(RCC_HB1Periph_USART2, ENABLE);
#ifdef WCH_PROFILE
#if Run_Core == Run_Core_V5F
    NVIC_SetAllocateIRQ(USART2_IRQn, Core_ID_V5F);
#else
    NVIC_SetAllocateIRQ(USART2_IRQn, Core_ID_V3F);
#endif
#endif
#endif
#endif
    SystemAndCoreClockUpdate();
#ifdef WCH_CONSOLE_OWNER
    console_init();
#elif !defined(WCH_PROFILE) && !defined(WCH_EXAMPLE) && !defined(WCH_H4_NO_UART)
    USART_Printf_Init(115200);
#endif
#ifdef WCH_H4_NO_UART
    wch_log(WCH_EVT_VERSION " ThreadX-" TX_RELEASE " " WCH_NAME(WCH_BOARD_ID), HCLKClock);
#else
    wch_log(WCH_EVT_VERSION " ThreadX-" TX_RELEASE, HCLKClock);
#endif
#if defined(Core_V3F) && Run_Core != Run_Core_V3F
#if Run_Core == Run_Core_V3FandV5F
    amp_init();
#endif
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    NVIC_WakeUp_V5F(Core_V5F_StartAddr);
#endif
#if defined(Core_V3F) && Run_Core == Run_Core_V5F
    for (;;)
        __asm__ volatile("wfi");
#else
#ifdef WCH_PROFILE
    profile_init();
#endif
#if defined(WCH_TICK_SYSTICK)
    wch_log("tick SysTick", WCH_SYSTICK_ID);
#else
    wch_log("tick TIM", WCH_TICK_TIM);
#endif
    tx_kernel_enter();
    wch_panic(WCH_FAULT_KERNEL_EXIT);
#endif
}
