/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ux_dcd_wch_usbfs.h
 * @brief WCH USBFS 全速设备控制器与 USBX 的连接接口。
 */
#ifndef WCH_UX_DCD_USBFS_H
#define WCH_UX_DCD_USBFS_H

#include "ux_api.h"

/** @brief 在 USBX 设备栈和设备类初始化后由线程调用一次。内部会等待控制器复位。
 *  @return 成功返回 UX_SUCCESS，否则返回 ThreadX 对象创建错误。
 */
UINT wch_usbfs_start(void);

/** @brief 板级提供 USBFS 的 48 MHz 时钟和中断优先级，返回时中断仍被屏蔽。 */
void wch_usbfs_clock_init(void);

/** @brief 经 ThreadX 统一中断入口调用，只处理硬件事务和通知线程。 */
void wch_usbfs_isr(void);

#endif
