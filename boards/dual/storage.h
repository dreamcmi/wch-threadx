/**
 * SPDX-License-Identifier: Apache-2.0
 * @file storage.h
 * @brief CH32H417QEU6 按在片容量选取固定用途的保留分区。
 */
#ifndef WCH_H417_STORAGE_H
#define WCH_H417_STORAGE_H

#include "storage/nor.h"

/** @brief 选择当前示例专用分区。返回静态只读描述，不打开或改写介质。 */
const WCH_NOR_DRIVER *wch_board_nor_partition(void);
#define wch_board_nor (*wch_board_nor_partition())

#endif
