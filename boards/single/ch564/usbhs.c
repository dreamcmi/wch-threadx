/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs.c
 * @brief CH564 高速 USB 设备口的 USB PLL 检查、UTMI 时钟和中断配置。
 */
#if defined(WCH_USBX_CH564) && defined(WCH_USBX_HS)
#include "wch_usbhs.h"
#include "wch_fault.h"
#include "ch564.h"

/** @brief 复用 SystemInit 已启动的 480 MHz USB PLL。端点就绪后由驱动开放中断。 */
void wch_usbhs_clock_init(void)
{
    _Static_assert(USBHS_DEV_IRQn == 34, "CH564 USBHS device IRQ");
    NVIC_DisableIRQ(USBHS_DEV_IRQn);
    NVIC_SetPriority(USBHS_DEV_IRQn, 0x80);

    /* CH564C 直接用 20 MHz 晶振，其他封装用以太网 PLL 的 20 MHz 输出。
     * ThreadX 节拍已经启动，不能在这里重启 PLL 或调用原厂 SysTick 延时。 */
    const uint32_t mask = RB_USBPLLON | RB_SW | RB_USBPLLSRC | RB_USBPLLCLK;
#ifdef WCH_USBX_CH564C
    const uint32_t expected = RB_USBPLLON | USB_PLL_SOURCE_HSE | USB_PLL_MUL_24;
#else
    _Static_assert(HSE_VALUE == 25000000u, "CH564 ETH PLL requires a 25 MHz HSE");
    const uint32_t expected = RB_USBPLLON | USB_PLL_SOURCE_ETH_PLL_OUT | USB_PLL_MUL_24;
    if (R8_SLP_WAKE_CTRL & RB_SLP_ETH_PWR_DN)
        wch_panic_detail(WCH_FAULT_CLOCK, R8_SLP_WAKE_CTRL);
#endif
    if ((R32_EXTEN_CTLR0 & mask) != expected || !(R32_EXTEN_CTLR1 & RB_HSEON) ||
        (R8_PLL_OUT_DIV >> 4) != 3u || SystemCoreClock != 120000000u)
        wch_panic_detail(WCH_FAULT_CLOCK, R32_EXTEN_CTLR0);

    /* 保持 UTMI 和 USB 时钟运行。保护寄存器解锁和写回之间不能插入其他访问。 */
    TX_INTERRUPT_SAVE_AREA
    TX_DISABLE
    RCC_SlpClkOff(&R8_SLP_CLK_OFF1, RB_SLP_CLK_UTMI | RB_SLP_CLK_USB, DISABLE);
    TX_RESTORE
}
#endif
