/**
 * SPDX-License-Identifier: Apache-2.0
 * @file wch_usbhs.h
 * @brief CH32H417、CH32X315、CH585M 突发 DMA 与 CH32V317 双缓冲 DMA 的 USBHS 设备接口。
 */
#ifndef WCH_USBHS_H
#define WCH_USBHS_H

#include "ux_api.h"

/* 兼容已导出的 V317 MRS3 工程，驱动内部只判断乒乓和突发两种 DMA 模式。 */
#if defined(WCH_USBHS_DOUBLE_BUFFER) && !defined(WCH_USBHS_PINGPONG)
#define WCH_USBHS_PINGPONG
#endif

#if !defined(WCH_USBX_HS) || defined(WCH_USBX_FS) ||                                               \
    defined(WCH_USBHS_BURST) == defined(WCH_USBHS_PINGPONG)
#error "Select exactly one USBHS device controller IP"
#endif

/** @brief 在 USBX 设备栈和设备类初始化后，从线程上下文启动一次控制器。
 *  @return 成功返回 UX_SUCCESS，否则返回对象创建错误。
 */
UINT wch_usbhs_start(void);

/** @brief 板级配置 USBHS 的参考时钟和中断优先级，返回时中断仍被屏蔽。 */
void wch_usbhs_clock_init(void);

/** @brief 经 ThreadX 统一中断入口调用，只处理硬件事务和通知线程。 */
void wch_usbhs_isr(void);

#ifdef WCH_USBHS_RX_GAP
/** @brief 设置 EP1 OUT 变长读的整包空闲间隔。由接收线程在两次读请求之间设置。
 *  @param us 0（默认）按 USBX 语义等到收满、短包、取消或超时。2～65536 以微秒为单位。
 *  @return 合法设置返回 UX_SUCCESS，否则返回 UX_INVALID_PARAMETER。不改变在途请求。
 */
UINT wch_usbhs_set_rx_gap(UINT us);

/** @brief 初始化后停表。H417 用 TIM6，X315 和 V317 用 TIM2，CH585M 用 TMR2。 */
void wch_hs_gap_init(void);
/** @brief 关中断后重装一次间隔。@param us 计时长度，单位 µs。 */
void wch_hs_gap_start(unsigned us);
/** @brief 关中断后停表并撤销待处理的到期事件。 */
void wch_hs_gap_stop(void);
/** @brief ThreadX 统一入口调用的空闲计时中断处理函数。 */
void wch_hs_gap_isr(void);
/** @brief 确认计时到期后由 DCD 检查进度，按需交付数据。 */
void wch_hs_gap_elapsed(void);
#endif

#ifdef WCH_USBHS_FAST_IRQ
/** @brief 关中断下尝试续传整包或暂停已传完的 IN 端点，禁止使用内核服务。
 *  @return 非零表示已处理。返回零时须在本次中断内保持关中断并进入 wch_usbhs_isr()。
 */
UINT wch_usbhs_try_advance(void);
#endif

#endif
