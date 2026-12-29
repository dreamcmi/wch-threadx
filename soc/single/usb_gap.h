/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usb_gap.h
 * @brief X315 和 V317 共用的 USBHS 接收计时。每个镜像由所选芯片的 usbhs.c 引入一次。
 */
#ifndef WCH_SINGLE_USB_GAP_H
#define WCH_SINGLE_USB_GAP_H

/** @brief 芯片层核对 TIM2 中断号、总线分频和时钟源，然后使能外设时钟。 */
static inline void gap_clock_enable(void);

enum
{
    GAP_TIMER_HZ = 1000000u,
    GAP_TIMER_MODE = TIM_OPM | TIM_URS
};

/** @brief 在设备连接前把 TIM2 配为 1 MHz 单次计时器，首个整包到达前停表。 */
void wch_hs_gap_init(void)
{
    gap_clock_enable();
    TIM2->CTLR1 = GAP_TIMER_MODE;
    TIM2->DMAINTENR = 0;
    TIM2->PSC = GAP_INPUT_HZ / GAP_TIMER_HZ - 1u;
    TIM2->ATRLR = 65535u;
    TIM2->SWEVGR = TIM_UG;
    TIM2->INTFR = 0;
    NVIC_ClearPendingIRQ(TIM2_IRQn);
    /* 同时挂起时让 USBHS（0x80）先结算收到的包，TIM2 再检查是否已经空闲。 */
    NVIC_SetPriority(TIM2_IRQn, 0xA0);
    TIM2->DMAINTENR = TIM_UIE;
    NVIC_EnableIRQ(TIM2_IRQn);
}

/** @brief 驱动在关中断的完成或取消路径停表，同时撤销上一笔请求的到期标志。 */
void wch_hs_gap_stop(void)
{
    TIM2->CTLR1 = GAP_TIMER_MODE;
    TIM2->INTFR = 0;
}

/** @brief 驱动在关中断状态下发布收包进度后重新计时。
 *  @param us 空闲间隔，单位 µs。有效范围为 2～65536，越界时停表。
 */
void wch_hs_gap_start(unsigned us)
{
    TIM2->CTLR1 = GAP_TIMER_MODE;
    if (us < 2u || us > 65536u)
    {
        TIM2->INTFR = 0;
        return;
    }
    /* UG 同时清零预分频器和计数器。URS 只允许溢出请求中断，启动前清除旧 UIF。 */
    TIM2->ATRLR = us - 1u;
    TIM2->SWEVGR = TIM_UG;
    TIM2->INTFR = 0;
    TIM2->CTLR1 = GAP_TIMER_MODE | TIM_CEN;
}

/** @brief 经 ThreadX 统一入口处理 TIM2。停表或重装后仍挂起的旧中断没有 UIF。 */
void wch_hs_gap_isr(void)
{
    if (!(TIM2->INTFR & TIM_UIF))
        return;
    TIM2->INTFR = 0;
    wch_hs_gap_elapsed();
}
#endif
