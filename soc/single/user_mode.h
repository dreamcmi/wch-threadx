/**
 * SPDX-License-Identifier: Apache-2.0
 * @file user_mode.h
 * @brief 单核 M/U 启动初始化与 PMP 配置模块的内部接口。
 */
#ifndef WCH_SINGLE_USER_MODE_H
#define WCH_SINGLE_USER_MODE_H

/** @brief 由 soc/single/pmp.c 或 pmp_stub.c 提供，首次调度前执行一次。 */
void wch_pmp_setup(void);

#endif
