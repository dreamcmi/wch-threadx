/**
 * SPDX-License-Identifier: Apache-2.0
 * @file spi_nor.h
 * @brief 独立的 SPI NOR 分区驱动，板级代码负责 SPI 总线和等待。
 */
#ifndef WCH_SPI_NOR_H
#define WCH_SPI_NOR_H
#include <stdint.h>

#define WCH_SPI_NOR_ERASE_BYTES 4096u

/** @brief 同步 SPI 总线，回调成功返回 1，出错返回 0。 */
typedef struct
{
    /** @brief 配置总线并释放片选。 */
    int (*init)(void);
    /** @brief 一次片选期间先发命令头，再传输数据。tx 为空时发 FF，rx 为空时丢弃输入。
     *  @param header 命令和可选地址。
     *  @param header_bytes 命令头字节数。
     *  @param tx 待发数据，可为空。
     *  @param rx 接收缓冲区，可为空。
     *  @param bytes 数据字节数，可以为零。返回前必须停止传输并释放片选。
     */
    int (*transfer)(const uint8_t *header, uint32_t header_bytes, const uint8_t *tx, uint8_t *rx,
                    uint32_t bytes);
    /** @brief 长时间忙时等待约 1 ms，可让出 CPU。 */
    int (*wait_ms)(void);
    /** @brief 可选。页编程后先忙轮询的次数，耗尽后按毫秒让出 CPU。 */
    unsigned (*program_polls)(void);
} wch_spi_bus;

/** @brief 只读识别芯片并绑定单个分区。所有操作串行调用，可阻塞。
 *  @param bus 板级回调表，分区使用期间必须有效。
 *  @param base 物理起点，按擦除块对齐。
 *  @param bytes 分区字节数，必须是擦除块的正整数倍。
 *  @return 识别并就绪返回 1，失败返回 0 且禁用原绑定。
 */
int wch_spi_nor_init(const wch_spi_bus *bus, uint32_t base, uint32_t bytes);

/** @brief 返回初始化时读到的 24 位 JEDEC ID，读取失败返回 0。 */
uint32_t wch_spi_nor_id(void);

/** @brief 同步读取分区内的数据。
 *  @param offset 相对分区起点的字节偏移。
 *  @param data 可写缓冲区。
 *  @param bytes 读取的字节数。
 *  @return 成功返回 1，参数或设备错误返回 0。
 */
int wch_spi_nor_read(uint32_t offset, void *data, uint32_t bytes);

/** @brief 同步编程并校验，跨页时自动拆分，不隐式擦除。
 *  @param offset 相对分区起点的字节偏移。
 *  @param data 目标内容，只允许将 1 改为 0。
 *  @param bytes 编程的字节数。
 *  @return 成功返回 1，错误返回 0，报错前可能已有部分数据写入。
 */
int wch_spi_nor_program(uint32_t offset, const void *data, uint32_t bytes);

/** @brief 擦除一个扇区，逐页读回检查。
 *  @param offset 分区内按擦除块对齐的字节偏移。
 *  @return 成功返回 1，参数或设备错误返回 0。
 */
int wch_spi_nor_erase(uint32_t offset);
#endif
