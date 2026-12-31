/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs.c
 * @brief CH32V20x、V205、L103、M103 和 M030 的 USBFS 设备时钟及调试引脚切换。
 */
#if defined(WCH_USBX) && defined(WCH_USBX_FS)
#include "wch_usbfs.h"
#include "wch_fault.h"
#if defined(WCH_USBX_V20X)
#include "ch32v20x_rcc.h"
#include "ch32v20x_gpio.h"
#elif defined(WCH_USBX_V205)
#include "ch32v205_rcc.h"
#elif defined(WCH_USBX_L103)
#include "ch32l103_rcc.h"
#include "ch32l103_gpio.h"
#elif defined(WCH_USBX_M030)
#include "ch32m030_rcc.h"
#else
#error "Select a supported USBFS clock configuration"
#endif

#ifdef WCH_USBFS_SHARED_SDI
/** @brief 合封调试脚的板子在复位后留出五秒下载窗口，再释放 SDI 引脚。 */
static void release_debug_pins(void)
{
    tx_thread_sleep(5u * TX_TIMER_TICKS_PER_SECOND);
#if defined(WCH_USBX_V20X)
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_AFIO | RCC_APB2Periph_GPIOA, ENABLE);
#elif defined(WCH_USBX_L103)
    RCC_PB2PeriphClockCmd(RCC_PB2Periph_AFIO | RCC_PB2Periph_GPIOA, ENABLE);
#else
#error "Unexpected shared SDI pins"
#endif
    /* 先将 PA13/PA14 的普通 GPIO 功能设成浮空输入，退出调试时不驱动 USB 线。 */
    GPIO_InitTypeDef pins = {0};
    pins.GPIO_Pin = GPIO_Pin_13 | GPIO_Pin_14;
    pins.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &pins);
    GPIO_PinRemapConfig(GPIO_Remap_SWJ_Disable, ENABLE);
}
#endif

/** @brief 从 USBX 初始化线程调用。复用启动时配置的主 PLL，USBFS 中断由 DCD 开启。 */
void wch_usbfs_clock_init(void)
{
#if defined(WCH_USBX_M030)
    _Static_assert(USBFS_IRQn == 45, "M030 USBFS IRQ");
    const uint32_t expected = 72000000u;
#elif defined(WCH_USBX_V205)
    _Static_assert(USBFS_IRQn == 59, "V205 USBFS IRQ");
    _Static_assert(HSE_VALUE == 8000000u, "V205 USBFS requires an 8 MHz HSE");
    const uint32_t expected = 192000000u;
#else
    _Static_assert(USBFS_IRQn == 59, "USBFS IRQ");
    const uint32_t expected = 96000000u;
#endif
    NVIC_DisableIRQ(USBFS_IRQn);
    NVIC_SetPriority(USBFS_IRQn, 0x80);
    if (!(RCC->CTLR & RCC_PLLRDY) || (RCC->CFGR0 & RCC_SWS) != RCC_SWS_PLL ||
        SystemCoreClock != expected)
        wch_panic_detail(WCH_FAULT_CLOCK, RCC->CFGR0);

#ifdef WCH_USBFS_SHARED_SDI
    release_debug_pins();
#endif
#if defined(WCH_USBX_V205)
    /* 192 MHz 主 PLL 四分频，独立的 USBHS PLL 保持原状态。 */
    RCC_USBCLKConfig(RCC_USBCLKSource_PLLCLK_Div4);
    RCC_USBFSCLKConfig(RCC_USBFSCLKSource_PLL);
#elif defined(WCH_USBX_V20X) || defined(WCH_USBX_L103)
    RCC_USBCLKConfig(RCC_USBCLKSource_PLLCLK_Div2);
#endif
#if defined(WCH_USBX_V20X)
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBFS, ENABLE);
#else
    /* M030 系统时钟为 PLL/2，USBFS 固定取 144 MHz PLL 的三分频。 */
    RCC_HBPeriphClockCmd(RCC_HBPeriph_USBFS, ENABLE);
#endif
}
#endif
