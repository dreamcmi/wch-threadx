/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs.c
 * @brief CH32H417QEU6-R0 的 P1 全速设备口，PA11/PA12 接 DM/DP，PB3/PB4 接 CC1/CC2。
 */
#if defined(WCH_USBX_H417) && defined(WCH_USBX_FS)
#include "ux_dcd_wch_usbfs.h"
#include "wch_fault.h"
#include "ch32h417.h"
#include "ch32h417_gpio.h"
#include "ch32h417_rcc.h"
#include "ch32h417_usbpd.h"

/** @brief 按 CH32H417EVT-1.81 的 USBPD_SNK 配置受电端 Rd，不发 PD 报文或控制 VBUS。 */
static void enable_cc_pulldowns(void)
{
    GPIO_InitTypeDef pins = {0};
    RCC_HB2PeriphClockCmd(RCC_HB2Periph_GPIOB | RCC_HB2Periph_AFIO, ENABLE);
    RCC_HBPeriphClockCmd(RCC_HBPeriph_USBPD, ENABLE);

    /* 先关上拉电流和低电压输出，再把两个 CC 引脚交给外设。 */
    USBPD->PORT_CC1 = CC_CMP_66 | CC_PD;
    USBPD->PORT_CC2 = CC_CMP_66 | CC_PD;
    AFIO->PCFR1 |= AFIO_PCFR1_USBPD_CC_HVT;
    GPIO_PinAFConfig(GPIOB, GPIO_PinSource3, GPIO_AF4);
    GPIO_PinAFConfig(GPIOB, GPIO_PinSource4, GPIO_AF4);
    pins.GPIO_Pin = GPIO_Pin_3 | GPIO_Pin_4;
    pins.GPIO_Mode = GPIO_Mode_AF_PP;
    pins.GPIO_Speed = GPIO_Speed_Very_High;
    GPIO_Init(GPIOB, &pins);
    /* 覆盖默认电流档的 CC 电压，调低检测阈值并保持 Rd。 */
    USBPD->PORT_CC1 = CC_CMP_22 | CC_PD;
    USBPD->PORT_CC2 = CC_CMP_22 | CC_PD;
}

/** @brief 由 V3F 的 USBX 初始化线程调用一次。等待主机识别 Rd 后准备 USBFS 时钟。
 *  @details 返回时 USBFS 中断仍被屏蔽，由设备控制器驱动准备好 EP0 后开放。
 */
void wch_usbfs_clock_init(void)
{
    _Static_assert(USBFS_IRQn == 67, "H417 USBFS IRQ");
    NVIC_DisableIRQ(USBFS_IRQn);
    NVIC_SetAllocateIRQ(USBFS_IRQn, Core_ID_V3F);
    enable_cc_pulldowns();
    UINT status = tx_thread_sleep(UX_MS_TO_TICK(240));
    if (status != TX_SUCCESS)
        wch_panic_detail(WCH_FAULT_APP_API, status);

    /* 按 SimulateCDC 取 480 MHz USBHS PLL 的十分频，不重置系统正在使用的 PLL。 */
    if ((RCC->PLLCFGR & RCC_SYSPLL_SEL) != RCC_SYSPLL_USBHS)
    {
        RCC_USBHS_PLLCmd(DISABLE);
        RCC_USBHSPLLCLKConfig((RCC->CTLR & RCC_HSERDY) ? RCC_USBHSPLLSource_HSE
                                                       : RCC_USBHSPLLSource_HSI);
        RCC_USBHSPLLReferConfig(RCC_USBHSPLLRefer_25M);
        RCC_USBHSPLLClockSourceDivConfig(RCC_USBHSPLL_IN_Div1);
        RCC_USBHS_PLLCmd(ENABLE);
    }
    unsigned limit = 1000000u;
    while (!(RCC->CTLR & RCC_USBHS_PLLRDY))
        if (!--limit)
            wch_panic_detail(WCH_FAULT_CLOCK, RCC->CTLR);
    RCC_USBFSCLKConfig(RCC_USBFSCLKSource_USBHSPLL);
    RCC_USBFS48ClockSourceDivConfig(RCC_USBFS_Div10);
    RCC_HBPeriphClockCmd(RCC_HBPeriph_OTG_FS, ENABLE);
    RCC_HB2PeriphClockCmd(RCC_HB2Periph_GPIOA, ENABLE);
    NVIC_SetPriority(USBFS_IRQn, 0x90);
}
#endif
