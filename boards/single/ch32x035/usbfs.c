/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs.c
 * @brief CH32X033、CH32X035 和 CH643 全速设备口。PC16 接 D−，PC17 接 D+。
 */
#if defined(WCH_USBX_FS) && (defined(WCH_USBX_X035) || defined(WCH_USBX_CH643))
#include "wch_usbfs.h"
#include "wch_device.h"
#include "wch_fault.h"
#if defined(WCH_USBX_CH643)
#include "ch643_gpio.h"
#include "ch643_rcc.h"
#else
#include "ch32x035_gpio.h"
#include "ch32x035_rcc.h"
#endif

/** @brief 用 4 V 门限区分供电档位，返回原厂 CH372Device 采用的 PHY 和 D+ 上拉配置。
 *  @details 原厂 PWR_VDD_SupplyVoltage() 会重设 SysTick。这里等待两个系统节拍，
 *           即使紧贴节拍边界也能覆盖比较器的 10 µs 建立时间。采样后恢复原门限。
 */
static uint32_t usbfs_phy_config(void)
{
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR, ENABLE);
    uint32_t previous = PWR->CTLR & PWR_CTLR_PLS;
    PWR->CTLR |= PWR_CTLR_PLS;
    UINT status = tx_thread_sleep(2);
    uint32_t low = PWR->CSR & PWR_CSR_PVDO;
    PWR->CTLR = (PWR->CTLR & ~PWR_CTLR_PLS) | previous;
    if (status != TX_SUCCESS)
        wch_panic_detail(WCH_FAULT_APP_API, status);

    /* 3.3 V 用 1.5 kΩ 上拉，5 V 用带限压的 10 kΩ 上拉。 */
    return low ? AFIO_CTLR_USB_PHY_V33 | AFIO_CTLR_UDP_PUE : AFIO_CTLR_UDP_PUE_1;
}

/** @brief 由 USBX 初始化线程调用一次，端点和 DMA 就绪后由 DCD 开放中断。 */
void wch_usbfs_clock_init(void)
{
    _Static_assert(USBFS_IRQn == 45, "USBFS IRQ");
    _Static_assert(HSI_VALUE == 48000000u && WCH_TIMER_HZ == HSI_VALUE, "USBFS requires 48 MHz");
    NVIC_DisableIRQ(USBFS_IRQn);
    NVIC_SetPriority(USBFS_IRQn, 0x90);
    uint32_t phy = usbfs_phy_config();
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_AFIO | RCC_APB2Periph_GPIOC, ENABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBFS, ENABLE);

    GPIO_InitTypeDef pin = {0};
    pin.GPIO_Pin = GPIO_Pin_16;
    pin.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOC, &pin);
    pin.GPIO_Pin = GPIO_Pin_17;
    pin.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_Init(GPIOC, &pin);
    AFIO->CTLR = (AFIO->CTLR & ~(AFIO_CTLR_UDM_PUE | AFIO_CTLR_UDP_PUE | AFIO_CTLR_USB_PHY_V33)) |
                 phy | AFIO_CTLR_USB_IOEN;
}
#endif
