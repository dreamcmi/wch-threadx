/**
 * SPDX-License-Identifier: Apache-2.0
 * @file lx_user.h
 * @brief NOR 介质通过驱动回调访问，两个后端都不支持直接映射读取。
 */
#ifndef WCH_LX_USER_H
#define WCH_LX_USER_H

#ifdef LX_DIRECT_READ
#error "The NOR port requires driver reads"
#endif

#define LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
#define LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
#ifndef LX_NOR_DISABLE_EXTENDED_CACHE
#define LX_NOR_DISABLE_EXTENDED_CACHE
#endif
#endif
