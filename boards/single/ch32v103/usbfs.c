/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs.c
 * @brief CH32V103 的 USBHD 全速设备口。PA11 接 D−，PA12 接 D+。
 */
#if defined(WCH_USBX_FS) && defined(WCH_USBX_V103)
#include "wch_usbfs.h"
#include "wch_fault.h"
#include "ch32v10x_rcc.h"

/** @brief 沿用 CH32V103EVT-2.9 的 PVD 第 6 档区分供电电压，采样后恢复原配置。
 *  @details 原厂 PWR_VDD_SupplyVoltage() 会重设 SysTick。这里在线程里睡眠两个节拍，
 *           即使紧贴节拍边界也能覆盖比较器的 10 µs 建立时间。
 */
static uint32_t usbfs_voltage(void)
{
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR, ENABLE);
    const uint32_t mask = PWR_CTLR_PVDE | PWR_CTLR_PLS;
    uint32_t previous = PWR->CTLR & mask;
    PWR->CTLR = (PWR->CTLR & ~mask) | PWR_CTLR_PLS_MODE6 | PWR_CTLR_PVDE;
    UINT status = tx_thread_sleep(2);
    uint32_t low = PWR->CSR & PWR_CSR_PVDO;
    PWR->CTLR = (PWR->CTLR & ~mask) | previous;
    if (status != TX_SUCCESS)
        wch_panic_detail(WCH_FAULT_APP_API, status);
    return low ? 0u : EXTEN_USB_5V_SEL;
}

/** @brief 由 USBX 初始化线程调用，选择 USBHD 引脚和 48 MHz 时钟。中断由 DCD 开启。 */
void wch_usbfs_clock_init(void)
{
    _Static_assert(USBFS_IRQn == 59, "V103 USBHD IRQ");
    _Static_assert(HSE_VALUE == 8000000u, "V103 USBHD requires an 8 MHz HSE");
    NVIC_DisableIRQ(USBFS_IRQn);
    NVIC_SetPriority(USBFS_IRQn, 0x80);
    const uint32_t mask = RCC_SWS | RCC_PLLSRC | RCC_PLLXTPRE | RCC_PLLMULL;
    const uint32_t expected = RCC_SWS_PLL | RCC_PLLSRC_HSE | RCC_PLLMULL9;
    if (!(RCC->CTLR & RCC_PLLRDY) || (RCC->CFGR0 & mask) != expected ||
        SystemCoreClock != 72000000u)
        wch_panic_detail(WCH_FAULT_CLOCK, RCC->CFGR0);

    uint32_t voltage = usbfs_voltage();
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);
    EXTEN->EXTEN_CTR = (EXTEN->EXTEN_CTR & ~EXTEN_USB_5V_SEL) | voltage | EXTEN_USBFS_IO_EN;
    RCC_USBCLKConfig(RCC_USBCLKSource_PLLCLK_1Div5);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBFS, ENABLE);
}
#endif
