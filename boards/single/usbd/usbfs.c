/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs.c
 * @brief CH32V20x 独立 USBD 全速设备口。PA11 接 D−，PA12 接 D+。
 */
#if defined(WCH_USBX_USBD) && defined(WCH_USBX_V20X)
#include "wch_usbfs.h"
#include "wch_device.h"
#include "wch_fault.h"
#include "ch32v20x_rcc.h"
#include "ch32v20x_gpio.h"

/** @brief USBX 初始化线程配置 USBD。控制器准备好 EP0 后再开启中断和 D+ 上拉。 */
void wch_usbfs_clock_init(void)
{
    _Static_assert(USB_HP_CAN1_TX_IRQn == 35 && USB_LP_CAN1_RX0_IRQn == 36, "USBD IRQ");
    _Static_assert(WCH_TIMER_HZ == 96000000u, "USBD requires a 96 MHz system PLL");
    NVIC_DisableIRQ(USB_HP_CAN1_TX_IRQn);
    NVIC_DisableIRQ(USB_LP_CAN1_RX0_IRQn);
    /* 关闭硬件嵌套后仅 [7:5] 有效，等时端点的完成中断先于普通 USB 事件。 */
    NVIC_SetPriority(USB_HP_CAN1_TX_IRQn, 0x80);
    NVIC_SetPriority(USB_LP_CAN1_RX0_IRQn, 0xA0);
    if (!(RCC->CTLR & RCC_PLLRDY) || (RCC->CFGR0 & RCC_SWS) != RCC_SWS_PLL ||
        SystemCoreClock != WCH_TIMER_HZ)
        wch_panic_detail(WCH_FAULT_CLOCK, RCC->CFGR0);

    /* 选择全速并断开内部上拉。LOCKUP_RSTF 写 1 清零，读改写时保留复位现场。 */
    EXTEN->EXTEN_CTR &= ~(EXTEN_USBD_LS | EXTEN_USBD_PU_EN | EXTEN_LOCKUP_RSTF);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);
    GPIO_InitTypeDef pins = {0};
    pins.GPIO_Pin = GPIO_Pin_11 | GPIO_Pin_12;
    pins.GPIO_Mode = GPIO_Mode_IN_FLOATING;
#ifdef WCH_USBFS_SHARED_SDI
    /* F8U6、G8R6 的 D+ 与 PA13 共脚。复位后保留五秒下载窗口。 */
    tx_thread_sleep(5u * TX_TIMER_TICKS_PER_SECOND);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_AFIO, ENABLE);
    pins.GPIO_Pin |= GPIO_Pin_13 | GPIO_Pin_14;
#endif
    GPIO_Init(GPIOA, &pins);
#ifdef WCH_USBFS_SHARED_SDI
    GPIO_PinRemapConfig(GPIO_Remap_SWJ_Disable, ENABLE);
#endif

    /* 与 CH32V20xEVT-2.52 的 USBD/CH372 相同，先选择 48 MHz 再开 APB1 时钟。 */
    RCC_USBCLKConfig(RCC_USBCLKSource_PLLCLK_Div2);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USB, ENABLE);
}
#endif
