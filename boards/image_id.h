/**
 * SPDX-License-Identifier: Apache-2.0
 * @file image_id.h
 * @brief 每个镜像只在板级入口定义一次固件身份，供烧录前核对 ELF 与 BIN。
 */
#ifndef WCH_IMAGE_ID_H
#define WCH_IMAGE_ID_H

#define WCH_ID_TEXT_INNER(x) #x
#define WCH_ID_TEXT(x) WCH_ID_TEXT_INNER(x)
#if defined(Core_V3F)
#define WCH_ID_CORE "v3f/" WCH_ID_TEXT(Run_Core)
#elif defined(Core_V5F)
#define WCH_ID_CORE "v5f/" WCH_ID_TEXT(Run_Core)
#else
#define WCH_ID_CORE "single"
#endif

/* 保留在可加载只读段中，即使最小应用没有引用它也不能被链接器回收。 */
const char wch_image_id[] __attribute__((used, retain, section(".rodata.wch_image_id"))) =
    "wch1/" WCH_ID_TEXT(WCH_BOARD_ID) "/" WCH_ID_CORE "/" WCH_ID_TEXT(WCH_IMAGE_ROLE);

#endif
