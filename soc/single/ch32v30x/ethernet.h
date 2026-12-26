/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ethernet.h
 * @brief 为 ETH 端口提供 CH32V30x 寄存器、收发配置和板级 PHY 接口。
 */
#ifndef WCH_V30X_ETHERNET_H
#define WCH_V30X_ETHERNET_H

#include "ch32v30x_eth.h"

/* 由芯片层选择 IP 能力和示例配置，驱动与 MAC 初始化共用接收校验设置。 */
#ifdef WCH_NETX_V317
/* 百兆数据与 ACK 交错发送，8 个槽覆盖主池除常驻 RX 外的 7 个包。 */
#define WCH_ETH_TX_COUNT 8
#define WCH_ETH_DIRECT_RX 1
#define WCH_ETH_RX_CHECKSUM 1
#define WCH_ETH_HAS_100M 1
#define WCH_ETH_PHY_IRQ 0u
#else
#include "ch32v30x_dbgmcu.h"
#define WCH_ETH_TX_COUNT 4
#define WCH_ETH_DIRECT_RX 0
#define WCH_ETH_RX_CHECKSUM 0
#define WCH_ETH_HAS_100M 0
#define WCH_ETH_PHY_IRQ ETH_DMA_IT_PHYLINK
/* 原厂 MAC_RAW 只对 V307 的 0x10 修订版执行额外的接收描述符恢复。 */
#define WCH_ETH_NEEDS_RBU_WORKAROUND() ((DBGMCU_GetCHIPID() & 0xF0u) == 0x10u)
#endif

/** @brief 按原厂字节序读取出厂地址，无有效单播地址时使用直连示例的本地地址。
 *  @param mac 接收 6 字节 MAC 地址。
 */
void wch_eth_mac(unsigned char mac[6]);

/** @brief PHY 时钟稳定后复位 DMA，设置帧过滤和本机地址。
 *  @param mac 本机 6 字节 MAC 地址。
 *  @return 成功为 1，复位超时为 0。
 */
int wch_eth_configure_mac(const unsigned char mac[6]);

/** @brief 驱动线程串行读取片内 PHY，独立报告 MDIO 事务结果。
 *  @param address PHY 地址。
 *  @param reg 当前页的寄存器编号。
 *  @param value 成功时写入寄存器值，允许为零。失败时保持不变。
 *  @return 成功为 1，控制器忙、读取超时或片内 PHY 无应答（全 1）为 0。
 */
int wch_eth_phy_read(uint16_t address, uint16_t reg, uint16_t *value);

/** @brief 在驱动线程中配置内置 PHY 和 MAC。调用前应屏蔽 ETH 中断。
 *  @param mac 本机 6 字节 MAC 地址。
 *  @return 成功返回 1，时钟、复位或 PHY 配置失败返回 0。成功后由驱动重新登记描述符。
 */
int wch_eth_init(const unsigned char mac[6]);

/** @brief 在驱动屏蔽中断后复位 MAC，停止 DMA 访问包池。 */
void wch_eth_stop(void);

/** @brief 在驱动线程中约每 10 ms 调用一次，串行推进协商，无需占用硬件定时器。
 *  @return 1 表示链路已建立，0 表示等待，-1 表示需要驱动重置 MAC 和描述符。
 */
int wch_eth_link(void);

#endif
