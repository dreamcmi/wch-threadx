/**
 * SPDX-License-Identifier: Apache-2.0
 * @file wch_usbfs.h
 * @brief CH32V20x 独立 USBD 的全速设备接口。
 */
#ifndef WCH_USBFS_H
#define WCH_USBFS_H

#include "ux_api.h"

#if !defined(WCH_USBX_USBD) || !defined(WCH_USBX_FS) || defined(WCH_USBX_HS)
#error "Select the USBD packet memory controller"
#endif

/** @brief 初始化 USBX 和设备类后在线程中调用一次。等待模拟电路稳定时会阻塞。
 *  @return 成功返回 UX_SUCCESS，失败返回 USBX 对象创建错误。
 */
UINT wch_usbfs_start(void);

/** @brief 板级配置 48 MHz 时钟、引脚及中断优先级，保持两路中断和上拉关闭。 */
void wch_usbfs_clock_init(void);

/** @brief USBD 高、低优先级向量都经 ThreadX 统一入口调用本函数。 */
void wch_usbfs_isr(void);

#endif
