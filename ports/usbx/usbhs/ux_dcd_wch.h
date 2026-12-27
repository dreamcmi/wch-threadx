/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ux_dcd_wch.h
 * @brief WCH USBHS 设备控制器与 USBX 的连接接口。
 */
#ifndef WCH_UX_DCD_H
#define WCH_UX_DCD_H

#include "ux_api.h"

/** @brief 在 USBX 设备栈和设备类初始化后，从线程上下文启动一次控制器。
 *  @return 成功返回 UX_SUCCESS，否则返回对象创建错误。
 */
UINT wch_usbhs_start(void);

/** @brief 板级配置 USBHS 的参考时钟和中断优先级，返回时中断仍被屏蔽。 */
void wch_usbhs_clock_init(void);

/** @brief 经 ThreadX 统一中断入口调用，只处理硬件事务和通知线程。 */
void wch_usbhs_isr(void);

#ifdef WCH_USBHS_FAST_IRQ
/** @brief 关中断下尝试续传双缓冲整包，禁止使用任何内核服务。
 *  @return 非零表示已处理，零表示保留现场交给 wch_usbhs_isr()。
 */
UINT wch_usbhs_try_advance(void);
#endif

#endif
