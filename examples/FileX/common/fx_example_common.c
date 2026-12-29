/**
 * SPDX-License-Identifier: Apache-2.0
 * @file fx_example_common.c
 * @brief FileX 示例公共实现：标准 RAM Disk 格式化/挂载辅助、CRC32 计算与状态码格式化。
 */
#include "fx_example_common.h"

UINT fx_ex_ram_volume_format_and_open(FX_EX_RAM_VOLUME *vol, const char *volume_name)
{
    if (vol == NULL || volume_name == NULL)
    {
        return FX_PTR_ERROR;
    }

    memset(vol, 0, sizeof(*vol));

    /* FileX API 接收非 const CHAR *，复制到局部可变缓冲避免修改字面量。 */
    CHAR label[12];
    size_t i = 0u;
    while (i < sizeof(label) - 1u && volume_name[i] != '\0')
    {
        label[i] = volume_name[i];
        ++i;
    }
    label[i] = '\0';

    UINT status = fx_media_format(&vol->media, _fx_ram_driver, vol->disk, vol->cache,
                                  (UINT)sizeof(vol->cache), label, 1u, FX_EX_ROOT_ENTRIES, 0u,
                                  FX_EX_RAM_SECTORS, FX_EX_SECTOR_SIZE, 1u, 1u, 1u);
    if (status != FX_SUCCESS)
    {
        return status;
    }

    return fx_ex_ram_volume_open(vol);
}

UINT fx_ex_ram_volume_open(FX_EX_RAM_VOLUME *vol)
{
    if (vol == NULL)
    {
        return FX_PTR_ERROR;
    }

    return fx_media_open(&vol->media, "RAM_DISK", _fx_ram_driver, vol->disk, vol->cache,
                         (ULONG)sizeof(vol->cache));
}

UINT fx_ex_ram_volume_close(FX_EX_RAM_VOLUME *vol)
{
    if (vol == NULL)
    {
        return FX_PTR_ERROR;
    }

    UINT status = fx_media_flush(&vol->media);
    if (status != FX_SUCCESS)
    {
        return status;
    }

    return fx_media_close(&vol->media);
}

ULONG fx_ex_crc32_update(ULONG crc, const void *data, size_t len)
{
    const uint8_t *bytes = (const uint8_t *)data;
    ULONG state = ~crc;

    for (size_t i = 0u; i < len; ++i)
    {
        state ^= (ULONG)bytes[i];
        for (UINT bit = 0u; bit < 8u; ++bit)
        {
            if ((state & 1u) != 0u)
            {
                state = (state >> 1u) ^ 0xEDB88320UL;
            }
            else
            {
                state >>= 1u;
            }
        }
    }

    return ~state;
}

const char *fx_ex_status_str(UINT status)
{
    switch (status)
    {
    case FX_SUCCESS:
        return "FX_SUCCESS";
    case FX_BOOT_ERROR:
        return "FX_BOOT_ERROR";
    case FX_MEDIA_INVALID:
        return "FX_MEDIA_INVALID";
    case FX_FAT_READ_ERROR:
        return "FX_FAT_READ_ERROR";
    case FX_NOT_FOUND:
        return "FX_NOT_FOUND";
    case FX_NOT_A_FILE:
        return "FX_NOT_A_FILE";
    case FX_ACCESS_ERROR:
        return "FX_ACCESS_ERROR";
    case FX_NOT_OPEN:
        return "FX_NOT_OPEN";
    case FX_FILE_CORRUPT:
        return "FX_FILE_CORRUPT";
    case FX_END_OF_FILE:
        return "FX_END_OF_FILE";
    case FX_NO_MORE_SPACE:
        return "FX_NO_MORE_SPACE";
    case FX_ALREADY_CREATED:
        return "FX_ALREADY_CREATED";
    case FX_INVALID_NAME:
        return "FX_INVALID_NAME";
    case FX_INVALID_PATH:
        return "FX_INVALID_PATH";
    case FX_NOT_DIRECTORY:
        return "FX_NOT_DIRECTORY";
    case FX_NO_MORE_ENTRIES:
        return "FX_NO_MORE_ENTRIES";
    case FX_DIR_NOT_EMPTY:
        return "FX_DIR_NOT_EMPTY";
    case FX_MEDIA_NOT_OPEN:
        return "FX_MEDIA_NOT_OPEN";
    case FX_PTR_ERROR:
        return "FX_PTR_ERROR";
    case FX_CALLER_ERROR:
        return "FX_CALLER_ERROR";
    case FX_BUFFER_ERROR:
        return "FX_BUFFER_ERROR";
    case FX_WRITE_PROTECT:
        return "FX_WRITE_PROTECT";
    case FX_INVALID_OPTION:
        return "FX_INVALID_OPTION";
    case FX_IO_ERROR:
        return "FX_IO_ERROR";
    case FX_NOT_ENOUGH_MEMORY:
        return "FX_NOT_ENOUGH_MEMORY";
    default:
        return "FX_OTHER";
    }
}
