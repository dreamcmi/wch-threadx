/**
 * SPDX-License-Identifier: Apache-2.0
 * @file fx_wch_nor.c
 * @brief 把 FileX 的同步扇区请求交给 LevelX，不直接访问硬件。
 */
#include "fx_wch_nor.h"
#include <string.h>

/** @brief 对齐缓冲直接交给 LevelX。未对齐时，每次只中转一个扇区。 */
static UINT transfer(WCH_NOR_VOLUME *volume, UINT op, ULONG sector, UCHAR *data)
{
    WCH_LX_NOR *nor = &volume->nor;
    if (op == FX_DRIVER_RELEASE_SECTORS)
    {
        UINT status = lx_nor_flash_sector_release(&nor->flash, sector);
        return status == LX_SECTOR_NOT_FOUND ? LX_SUCCESS : status;
    }

    UCHAR *buffer = (uintptr_t)data & 3u ? (UCHAR *)volume->staging : data;
    if (op == FX_DRIVER_READ)
    {
        UINT status = lx_nor_flash_sector_read(&nor->flash, sector, buffer);
        if (status == LX_SUCCESS && buffer != data)
            memcpy(data, buffer, WCH_NOR_SECTOR_BYTES);
        return status;
    }

    if (buffer != data)
        memcpy(buffer, data, WCH_NOR_SECTOR_BYTES);
    return lx_nor_flash_sector_write(&nor->flash, sector, buffer);
}

static UINT sectors(FX_MEDIA *media, UINT op, ULONG first, ULONG count)
{
    WCH_NOR_VOLUME *volume = media->fx_media_driver_info;
    ULONG limit = volume->nor.driver->sectors;
    UCHAR *data = op == FX_DRIVER_RELEASE_SECTORS ? NULL : media->fx_media_driver_buffer;
    if (volume->nor.error || first >= limit || count > limit - first ||
        (!data && op != FX_DRIVER_RELEASE_SECTORS))
        return FX_IO_ERROR;
    for (ULONG i = 0; i < count; ++i)
    {
        UINT status = transfer(volume, op, first + i, data);
        if (status != LX_SUCCESS || volume->nor.error)
        {
            if (!volume->nor.error)
                volume->nor.error = status;
            return FX_IO_ERROR;
        }
        if (data)
            data += WCH_NOR_SECTOR_BYTES;
    }
    return FX_SUCCESS;
}

/** @brief 单一 FAT 卷不带分区表。所有底层操作在返回前完成。 */
static VOID filex_driver(FX_MEDIA *media)
{
    UINT op = media->fx_media_driver_request;
    UINT status = FX_SUCCESS;
    switch (op)
    {
    case FX_DRIVER_INIT:
        media->fx_media_driver_write_protect = FX_FALSE;
        media->fx_media_driver_free_sector_update = FX_TRUE;
        break;
    case FX_DRIVER_BOOT_READ:
    case FX_DRIVER_BOOT_WRITE:
        status = sectors(media, op == FX_DRIVER_BOOT_READ ? FX_DRIVER_READ : FX_DRIVER_WRITE, 0, 1);
        break;
    case FX_DRIVER_READ:
    case FX_DRIVER_WRITE:
    case FX_DRIVER_RELEASE_SECTORS:
        if (media->fx_media_hidden_sectors ||
            media->fx_media_bytes_per_sector != WCH_NOR_SECTOR_BYTES)
            status = FX_IO_ERROR;
        else
            status = sectors(media, op, media->fx_media_driver_logical_sector,
                             media->fx_media_driver_sectors);
        break;
    case FX_DRIVER_FLUSH:
        if (((WCH_NOR_VOLUME *)media->fx_media_driver_info)->nor.error)
            status = FX_IO_ERROR;
        break;
    case FX_DRIVER_ABORT:
    case FX_DRIVER_UNINIT:
        break;
    default:
        status = FX_IO_ERROR;
        break;
    }
    media->fx_media_driver_status = status;
}

UINT wch_nor_mount(WCH_NOR_VOLUME *volume, const WCH_NOR_DRIVER *driver, VOID *cache, ULONG size)
{
    if (!volume || !driver || !cache || ((uintptr_t)cache & 3u) || size < WCH_NOR_SECTOR_BYTES)
        return FX_INVALID_OPTION;
    UINT fresh = 0;
    UINT result = wch_lx_open(&volume->nor, driver, &fresh);
    if (result != LX_SUCCESS)
        return result == LX_SYSTEM_INVALID_FORMAT ? FX_MEDIA_INVALID : FX_IO_ERROR;

    UINT status = volume->nor.error ? FX_IO_ERROR : FX_SUCCESS;
    if (fresh && status == FX_SUCCESS)
    {
        status = fx_media_format(&volume->media, filex_driver, volume, cache, size, "WCHNOR", 1, 16,
                                 0, driver->sectors, WCH_NOR_SECTOR_BYTES, 1, 1, 1);
        if (status == FX_SUCCESS && wch_lx_mark(&volume->nor) != LX_SUCCESS)
            status = FX_IO_ERROR;
    }
    if (status == FX_SUCCESS)
        status = fx_media_open(&volume->media, "NOR", filex_driver, volume, cache, size);
    if (status != FX_SUCCESS)
        lx_nor_flash_close(&volume->nor.flash);
    return status;
}

UINT wch_nor_unmount(WCH_NOR_VOLUME *volume)
{
    if (!volume || volume->nor.flash.lx_nor_flash_state != LX_NOR_FLASH_OPENED)
        return FX_MEDIA_NOT_OPEN;
    UINT status = fx_media_close(&volume->media);
    /* FileX 刷新失败时会中止介质。此时仍须释放 LevelX，不能丢失原始错误。 */
    if (status != FX_SUCCESS && volume->media.fx_media_id != FX_MEDIA_ABORTED_ID &&
        volume->media.fx_media_id != FX_MEDIA_CLOSED_ID)
        return status;
    UINT result = lx_nor_flash_close(&volume->nor.flash);
    if (status != FX_SUCCESS)
        return status;
    return result == LX_SUCCESS && !volume->nor.error ? FX_SUCCESS : FX_IO_ERROR;
}
