/**
 * SPDX-License-Identifier: Apache-2.0
 * @file lx_wch_nor.h
 * @brief LevelX 的 NOR 回调和卷标识，独立于 FileX 和具体开发板。
 */
#ifndef LX_WCH_NOR_H
#define LX_WCH_NOR_H

#include "storage/nor.h"
#include "lx_api.h"

enum
{
    WCH_NOR_SECTOR_BYTES = 512
};

typedef struct
{
    LX_NOR_FLASH flash;
    const WCH_NOR_DRIVER *driver;
    ULONG scratch[LX_NOR_SECTOR_SIZE]; /**< LevelX 进行块回收时独占。 */
    volatile UINT error;               /**< 首次报告的 LevelX 错误。 */
} WCH_LX_NOR;

/** @brief 调用驱动识别器件，检查卷标识和空白状态后打开 LevelX。
 *  @param nor 静态或已清零的卷状态。仅限独占介质的线程调用。
 *  @param driver 挂载期间始终有效的分区和回调表。
 *  @param fresh 未识别且全空白的分区返回 1，调用方首次建卷后须写入标识。
 *  @return LX_SUCCESS、LX_SYSTEM_INVALID_FORMAT 或底层错误码。
 */
UINT wch_lx_open(WCH_LX_NOR *nor, const WCH_NOR_DRIVER *driver, UINT *fresh);

/** @brief 上层格式化成功后登记卷标识。仅首次建卷调用。
 *  @param nor 已打开的新卷。
 *  @return LX_SUCCESS 或 LX_ERROR。
 */
UINT wch_lx_mark(WCH_LX_NOR *nor);

#endif
