/**
 * SPDX-License-Identifier: Apache-2.0
 * @file fx_wch_nor.h
 * @brief FileX 通过 LevelX 挂载 NOR 卷，调用方提供状态和分区。
 */
#ifndef FX_WCH_NOR_H
#define FX_WCH_NOR_H

#include "fx_api.h"
#include "lx_wch_nor.h"

typedef struct
{
    FX_MEDIA media;
    WCH_LX_NOR nor;
    ULONG staging[LX_NOR_SECTOR_SIZE]; /**< 仅非对齐传输使用，与回收缓冲分离。 */
} WCH_NOR_VOLUME;

/** @brief 在独占设备的工作线程中挂载，首次仅为全空白分区建卷。
 *  @param volume 静态或已清零的卷，成功后将其 media 成员传给 FileX。
 *  @param driver 由板级选择的分区与驱动，卸载前保持有效。
 *  @param cache 4 字节对齐的 FileX 缓冲，卸载前由卷独占。
 *  @param size 缓冲字节数，至少 512。
 *  @return FX_SUCCESS 或 FileX 错误码。
 */
UINT wch_nor_mount(WCH_NOR_VOLUME *volume, const WCH_NOR_DRIVER *driver, VOID *cache, ULONG size);

/** @brief 关闭所有文件后在挂载线程中调用，可阻塞。
 *  @param volume 当前卷。先关闭 FileX，再关闭 LevelX。
 *  @return FX_SUCCESS 或 FileX 错误码。
 */
UINT wch_nor_unmount(WCH_NOR_VOLUME *volume);
#endif
