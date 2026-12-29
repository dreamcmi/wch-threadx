/**
 * SPDX-License-Identifier: Apache-2.0
 * @file fx_user.h
 * @brief FileX 缓存配置。保留 ThreadX 互斥保护和 FileX 系统定时器。
 */
#ifndef WCH_FX_USER_H
#define WCH_FX_USER_H

/* 只为应用实际提供的缓存扇区分配管理项，允许特定示例按需扩大。 */
#ifndef FX_MAX_SECTOR_CACHE
#ifdef WCH_SOC_CH32H4
#define FX_MAX_SECTOR_CACHE 8
#else
#define FX_MAX_SECTOR_CACHE 4
#endif
#endif

#endif
