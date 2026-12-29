/**
 * SPDX-License-Identifier: Apache-2.0
 * @file lx_user.h
 * @brief CH32H417 LevelX 示例配置。启用驱动控制块传参，适配多实例与模拟器后端。
 */
#ifndef WCH_DUAL_LX_USER_H
#define WCH_DUAL_LX_USER_H

#ifdef LX_DIRECT_READ
#error "H417 NOR uses driver callbacks for the physical Flash encoding"
#endif

#define LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
#define LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
#ifndef LX_NOR_DISABLE_EXTENDED_CACHE
#define LX_NOR_DISABLE_EXTENDED_CACHE
#endif

#endif
