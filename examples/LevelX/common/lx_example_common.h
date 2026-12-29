/**
 * SPDX-License-Identifier: Apache-2.0
 * @file lx_example_common.h
 * @brief LevelX 示例公共头：紧凑 RAM 模拟 NOR/NAND Flash 驱动、FileX 桥接驱动与状态码辅助。
 */
#ifndef LX_EXAMPLE_COMMON_H
#define LX_EXAMPLE_COMMON_H

#include "example_common.h"
#include "lx_api.h"
#ifdef WCH_FILEX
#include "fx_api.h"
#endif

/** @brief LevelX 示例工作线程栈大小与默认优先级。 */
#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 32)
#define LX_EX_STACK_SIZE 1536u
#else
#define LX_EX_STACK_SIZE 2048u
#endif
#define LX_EX_THREAD_PRIO 10u

/** @brief 将常见 LevelX 状态码转换为可读名称。
 *  @param status LevelX API 返回值。
 *  @return 静态常量字符串。
 */
const char *lx_ex_status_str(UINT status);

/* ============================================================================
 * 1. 紧凑 RAM 模拟 NOR Flash 后端（仅在未启用真实硬件且非 NAND 模式时启用）
 * ============================================================================ */
#if defined(WCH_LEVELX_NOR_SIM) || (!defined(WCH_LEVELX_HW) && !defined(WCH_LEVELX_NAND_SIM))

#define LX_EX_NOR_SECTOR_BYTES 512u
#define LX_EX_NOR_SECTOR_WORDS (LX_EX_NOR_SECTOR_BYTES / sizeof(ULONG))

/* 根据目标 RAM 裁剪块数与每块扇区数：
   LevelX NOR 每块保留 1 个元数据扇区，并预留至少 1 块供磨损回收。 */
#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 32)
/* 4 块 × 4 扇区 × 512 B = 8 KiB：每块 3 个数据扇区，共 12 物理扇区，对外提供 8 逻辑扇区。 */
#define LX_EX_NOR_BLOCKS 4u
#define LX_EX_NOR_SECTORS_PER_BLOCK 4u
#define LX_EX_NOR_LOGICAL_SECTORS 8u
#else
/* 6 块 × 8 扇区 × 512 B = 24 KiB：每块 7 个数据扇区，共 42 物理扇区，对外提供 32 逻辑扇区。 */
#define LX_EX_NOR_BLOCKS 6u
#define LX_EX_NOR_SECTORS_PER_BLOCK 8u
#define LX_EX_NOR_LOGICAL_SECTORS 32u
#endif

#define LX_EX_NOR_BLOCK_WORDS (LX_EX_NOR_SECTORS_PER_BLOCK * LX_EX_NOR_SECTOR_WORDS)
#define LX_EX_NOR_TOTAL_WORDS (LX_EX_NOR_BLOCKS * LX_EX_NOR_BLOCK_WORDS)

/** @brief RAM 模拟 NOR Flash 控制与统计状态（遵循真实 NOR 1->0 编程与整块擦除规则）。 */
typedef struct
{
    ULONG memory[LX_EX_NOR_TOTAL_WORDS];      /**< 模拟 NOR 物理存储阵列。 */
    ULONG sector_buf[LX_EX_NOR_SECTOR_WORDS]; /**< LevelX 内部回收独占的 512 B 扇区缓冲。 */
    ULONG erase_count[LX_EX_NOR_BLOCKS];      /**< 各物理块实际擦除次数统计。 */
    ULONG read_calls;                         /**< 驱动读调用计数。 */
    ULONG write_calls;                        /**< 驱动写调用计数。 */
    ULONG erase_calls;                        /**< 驱动块擦除调用计数。 */
    ULONG illegal_write_count;                /**< 拦截的非法 0->1 写入次数。 */
    ULONG write_fail_after;                   /**< 非 0 时：第 N 次写操作触发模拟掉电失败。 */
    ULONG write_ops_since_arm;                /**< 自设定故障注入点后的写调用计数。 */
    UINT power_lost;                          /**< 非 0 表示已触发模拟掉电，后续写入全部拒绝。 */
    UINT last_system_error;                   /**< 最近一次 system_error 回调记录的错误码。 */
} LX_EX_NOR_SIM;

/** @brief 将 RAM 模拟 NOR 全片擦除为 0xFF 并复位统计与故障注入状态。
 *  @param sim 模拟器实例指针。
 */
void lx_ex_nor_sim_reset(LX_EX_NOR_SIM *sim);

/** @brief 配置模拟掉电注入点（在第 fail_on_write 次底层写调用时中止并拒绝后续写）。
 *  @param sim 模拟器实例指针。
 *  @param fail_on_write 触发掉电的写调用序号（1 表示下次写立即失败；0 表示关闭注入）。
 */
void lx_ex_nor_sim_arm_power_loss(LX_EX_NOR_SIM *sim, ULONG fail_on_write);

/** @brief 恢复模拟供电（清除 power_lost 与写故障计数，保留 Flash 阵列中的半写状态）。
 *  @param sim 模拟器实例指针。
 */
void lx_ex_nor_sim_restore_power(LX_EX_NOR_SIM *sim);

/** @brief LevelX NOR 驱动初始化回调（供 lx_nor_flash_open_extended 使用）。
 *  @param nor_flash LevelX NOR 实例，须通过 driver_info_ptr 传入 LX_EX_NOR_SIM *。
 *  @return LX_SUCCESS 或 LX_ERROR。
 */
UINT lx_ex_nor_sim_driver_init(LX_NOR_FLASH *nor_flash);

/** @brief 绕过 LevelX 直接按字写入模拟 NOR（仅用于教学演示 1->0 物理编程约束）。
 *  @param sim 模拟器实例指针。
 *  @param word_offset 相对起始地址的 32 位字偏移。
 *  @param value 待写入的 32 位字。
 *  @return LX_SUCCESS 表示合法写入；LX_INVALID_WRITE 表示企图将 0 改写为 1。
 */
UINT lx_ex_nor_sim_raw_write_word(LX_EX_NOR_SIM *sim, ULONG word_offset, ULONG value);

#ifdef WCH_FILEX
/** @brief FileX + LevelX RAM NOR 联合卷控制块。 */
typedef struct
{
    FX_MEDIA media;
    LX_NOR_FLASH flash;
    LX_EX_NOR_SIM sim;
    ULONG staging[LX_EX_NOR_SECTOR_WORDS];
    _Alignas(4) UCHAR cache[2u * LX_EX_NOR_SECTOR_BYTES];
} FX_EX_LX_NOR_VOLUME;

/** @brief 供 FileX 调用的 LevelX RAM NOR 块设备驱动入口。
 *  @param media_ptr FileX 介质控制块（fx_media_driver_info 须指向 FX_EX_LX_NOR_VOLUME）。
 */
VOID fx_ex_lx_nor_sim_driver(FX_MEDIA *media_ptr);
#endif /* WCH_FILEX */

#endif /* NOR_SIM */

/* ============================================================================
 * 2. 紧凑 RAM 模拟 NAND Flash 后端（仅在 WCH_LEVELX_NAND_SIM 下编译）
 * ============================================================================ */
#if defined(WCH_LEVELX_NAND_SIM)

/* LevelX 6.5.2 NAND 架构要求：
   - 至少 8 页/块（元数据重建一次最多写入 7 页：4 页表 + 2 页状态 + 1 页链接）。
   - 默认 LX_NAND_FLASH_MAX_METADATA_BLOCKS=4，峰值占用 8 个元数据块 + 至少 2 个数据/回收块。
   因此 32 KiB RAM 目标采用 12 块 × 8 页 × (128 B + 12 B spare) ≈ 13.1 KiB（256B ECC 填充计算），
   大于 32 KiB RAM 目标采用 12 块 × 8 页 × (512 B + 16 B spare) ≈ 49.5 KiB。 */
#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 32)
#define LX_EX_NAND_BLOCKS 12u
#define LX_EX_NAND_PAGES_PER_BLOCK 8u
#define LX_EX_NAND_BYTES_PER_PAGE 128u
#define LX_EX_NAND_SPARE_BYTES 12u
#define LX_EX_NAND_LOGICAL_SECTORS 16u
#define LX_EX_NAND_WORK_WORDS 224u /* 896 B，满足 128 B 页下全部表与双页缓冲需求 */
#define LX_EX_NAND_FX_CACHE_BYTES 512u
#else
#define LX_EX_NAND_BLOCKS 12u
#define LX_EX_NAND_PAGES_PER_BLOCK 8u
#define LX_EX_NAND_BYTES_PER_PAGE 512u
#define LX_EX_NAND_SPARE_BYTES 16u
#define LX_EX_NAND_LOGICAL_SECTORS 16u
#define LX_EX_NAND_WORK_WORDS 768u /* 3072 B，大于最低需求 2624 B */
#define LX_EX_NAND_FX_CACHE_BYTES 2048u
#endif

#define LX_EX_NAND_WORDS_PER_PAGE (LX_EX_NAND_BYTES_PER_PAGE / sizeof(ULONG))
#define LX_EX_NAND_BAD_BLOCK_POS 0u
#define LX_EX_NAND_SPARE_DATA2_OFFSET 2u
#define LX_EX_NAND_SPARE_DATA2_LEN 2u
#define LX_EX_NAND_SPARE_DATA1_OFFSET 4u
#define LX_EX_NAND_SPARE_DATA1_LEN 4u
#define LX_EX_NAND_ECC_POS 8u
#define LX_EX_NAND_ECC_CHUNKS ((LX_EX_NAND_BYTES_PER_PAGE + 255u) / 256u)
#define LX_EX_NAND_ECC_LEN (LX_EX_NAND_ECC_CHUNKS * 3u)
#define LX_EX_NAND_ECC_WORK_WORDS ((LX_EX_NAND_ECC_CHUNKS * 256u) / sizeof(ULONG))

/** @brief 单个模拟 NAND 物理页结构（主数据区 + Spare/OOB 区）。 */
typedef struct
{
    ULONG data[LX_EX_NAND_WORDS_PER_PAGE];
    UCHAR spare[LX_EX_NAND_SPARE_BYTES];
} LX_EX_NAND_PAGE;

/** @brief 单个模拟 NAND 物理块结构。 */
typedef struct
{
    LX_EX_NAND_PAGE pages[LX_EX_NAND_PAGES_PER_BLOCK];
} LX_EX_NAND_BLOCK;

/** @brief RAM 模拟 NAND Flash 完整状态（含 256B 软件 ECC、坏块标记与擦写计数）。 */
typedef struct
{
    LX_EX_NAND_BLOCK blocks[LX_EX_NAND_BLOCKS]; /**< 模拟 NAND 物理块阵列。 */
    ULONG work_mem[LX_EX_NAND_WORK_WORDS];     /**< 供 LevelX NAND 元数据与页缓冲独占的工作内存。 */
    ULONG ecc_work[LX_EX_NAND_ECC_WORK_WORDS]; /**< 256 B 整数倍对齐 ECC 校验缓冲，避免占线程栈。 */
    ULONG erase_count[LX_EX_NAND_BLOCKS];      /**< 各物理块实际擦除次数。 */
    ULONG page_reads;                          /**< 页读次数。 */
    ULONG page_writes;                         /**< 页写次数。 */
    ULONG block_erases;                        /**< 块擦除次数。 */
    ULONG ecc_corrected_count;     /**< 读取时通过 256B ECC 自动纠正的 1-bit 错误次数。 */
    ULONG ecc_uncorrectable_count; /**< 检测到的不可纠正多比特错误次数。 */
    UINT last_system_error;        /**< 最近一次 system_error 回调错误码。 */
} LX_EX_NAND_SIM;

/** @brief 将 RAM 模拟 NAND 全片擦除为 0xFF 并清空统计信息。
 *  @param sim 模拟器实例指针。
 */
void lx_ex_nand_sim_reset(LX_EX_NAND_SIM *sim);

/** @brief 在模拟 NAND 中将指定物理块标记为出厂/运行期坏块（写入 spare[0] = LX_NAND_BAD_BLOCK）。
 *  @param sim 模拟器实例指针。
 *  @param block 物理块号（0 ~ LX_EX_NAND_BLOCKS - 1）。
 */
void lx_ex_nand_sim_mark_bad_block(LX_EX_NAND_SIM *sim, ULONG block);

/** @brief 向指定物理页数据区注入 1 比特翻转，用于验证读取路径的 256B ECC 自动纠错能力。
 *  @param sim 模拟器实例指针。
 *  @param block 物理块号。
 *  @param page 块内页号。
 *  @param byte_offset 页内字节偏移（0 ~ LX_EX_NAND_BYTES_PER_PAGE - 1）。
 *  @param bit_index 翻转比特位（0 ~ 7）。
 */
void lx_ex_nand_sim_inject_bit_flip(LX_EX_NAND_SIM *sim, ULONG block, ULONG page, ULONG byte_offset,
                                    UINT bit_index);

/** @brief LevelX NAND 驱动初始化回调（供 lx_nand_flash_format_extended / open_extended 使用）。
 *  @param nand_flash LevelX NAND 实例，须通过 driver_info_ptr 传入 LX_EX_NAND_SIM *。
 *  @return LX_SUCCESS 或 LX_ERROR。
 */
UINT lx_ex_nand_sim_driver_init(LX_NAND_FLASH *nand_flash);

#ifdef WCH_FILEX
/** @brief FileX + LevelX RAM NAND 联合卷控制块。 */
typedef struct
{
    FX_MEDIA media;
    LX_NAND_FLASH flash;
    LX_EX_NAND_SIM sim;
    ULONG staging[LX_EX_NAND_WORDS_PER_PAGE];
    _Alignas(4) UCHAR cache[LX_EX_NAND_FX_CACHE_BYTES];
} FX_EX_LX_NAND_VOLUME;

/** @brief 供 FileX 调用的 LevelX RAM NAND 块设备驱动入口。
 *  @param media_ptr FileX 介质控制块（fx_media_driver_info 须指向 FX_EX_LX_NAND_VOLUME）。
 */
VOID fx_ex_lx_nand_sim_driver(FX_MEDIA *media_ptr);
#endif /* WCH_FILEX */

#endif /* WCH_LEVELX_NAND_SIM */

#endif /* LX_EXAMPLE_COMMON_H */
