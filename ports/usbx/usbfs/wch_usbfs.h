/**
 * SPDX-License-Identifier: Apache-2.0
 * @file wch_usbfs.h
 * @brief USBFS 单缓冲设备接口，适用于 CH32H417QEU6、CH32V317WCU6、CH585M 和 CH592F。
 */
#ifndef WCH_USBFS_H
#define WCH_USBFS_H

#include "ux_api.h"

#if !defined(WCH_USBX_FS) || defined(WCH_USBX_HS)
#error "Select only the USBFS device controller"
#endif

/** @brief 在 USBX 设备栈和设备类初始化后由线程调用一次。内部会等待控制器复位。
 *  @return 成功返回 UX_SUCCESS，否则返回 ThreadX 对象创建错误。
 */
UINT wch_usbfs_start(void);

/** @brief 板级提供 USBFS 的 48 MHz 时钟和中断优先级，返回时中断仍被屏蔽。 */
void wch_usbfs_clock_init(void);

/** @brief 经 ThreadX 统一中断入口调用，只处理硬件事务和通知线程。 */
void wch_usbfs_isr(void);

#ifdef WCH_USBFS_RX_GAP
/** @brief 连接 USBFS 前初始化 EP1 OUT 的单次计时器，保持停止状态。 */
void wch_usbfs_gap_init(void);

/** @brief 在关中断期间停表并清除到期标志。 */
void wch_usbfs_gap_stop(void);

/** @brief 收到可继续接收的满包后重新计时。快速中断也会调用，仅可使用整数和寄存器。 */
void wch_usbfs_gap_restart(void);

/** @brief 读取并清除到期标志。旧的挂起中断在重装后到达时返回 0。 */
UINT wch_usbfs_gap_elapsed(void);

/** @brief 经 ThreadX 统一中断入口调用，结算空闲的 EP1 OUT 请求。 */
void wch_usbfs_gap_isr(void);

#ifdef WCH_USBFS_FAST_IRQ
/** @brief 纯 M 态下由关中断的 USBFS 汇编入口调用，不使用内核服务。
 *  @return 1 表示已续传整包。0 表示未改变状态，须继续进入常规中断入口。
 */
UINT wch_usbfs_try_advance(void);
#endif
#endif

#endif
