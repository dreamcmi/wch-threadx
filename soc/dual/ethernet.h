/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ethernet.h
 * @brief 为 ETH 端口提供 CH32H417 寄存器、收发配置和板级 PHY 接口。
 */
#ifndef WCH_H417_ETHERNET_H
#define WCH_H417_ETHERNET_H

#include "ch32h417_eth.h"

/* 芯片层为共用 ETH MAC 驱动选择收发槽、直接递交和硬件接收校验和。
 * 实板确认 CH32H417 ETH TX DMA 忽略 Buffer1Addr 低 2 位，需 4 字节对齐发送槽；
 * RX DMA 结束时可写至下一个 32 字节边界，须预留 32 字节尾余量防止覆写相邻 NX_PACKET 头。
 * 直连主机允许 64 个 UDP 满帧同时在途。每帧独占一个对齐发送槽，避免发满后丢包。 */
#ifdef WCH_NETX_SERVICE
/* 服务示例需为协议线程、TLS 记录或 MQTT 会话留出内存。 */
#define WCH_ETH_RX_COUNT 8
#define WCH_ETH_TX_COUNT 16
#else
#define WCH_ETH_RX_COUNT 16
#define WCH_ETH_TX_COUNT 64
#endif
#define WCH_ETH_RX_BYTES 1524u
#define WCH_ETH_RX_TAIL_PAD 32u
/* 连续短帧下可能遇到当前槽仍为 DMA 所有、下一槽已完成的情况。 */
#define WCH_ETH_RX_GAP_RECOVERY 1
/* RX 使用连续描述符和末槽 RER 回绕，避免连续短帧时 DMA 链指针跑出接收表。 */
#define WCH_ETH_RX_RING 1
#define WCH_ETH_TX_ALIGN_4 1
#define WCH_ETH_DIRECT_RX 1
/* 双栈使用协议栈校验，避免把 IPv4 的 MAC 状态位推断应用到 IPv6 扩展头。 */
#ifdef NX_DISABLE_IPV6
#define WCH_ETH_RX_CHECKSUM 1
#else
#define WCH_ETH_RX_CHECKSUM 0
#endif
#define WCH_ETH_TX_CHECKSUM 0
#define WCH_ETH_HAS_100M 1
#define WCH_ETH_PHY_IRQ 0u

/** @brief 按原厂字节序读取出厂地址，无有效单播地址时使用直连示例的本地地址。
 *  @param mac 接收 6 字节 MAC 地址。
 */
void wch_eth_mac(unsigned char mac[6]);

/** @brief PHY 退出复位后执行 DMA 软复位，设置帧过滤、校验和和本机地址。
 *  @param mac 本机 6 字节 MAC 地址。
 *  @return 成功为 1，软复位超时为 0。
 */
int wch_eth_configure_mac(const unsigned char mac[6]);

/** @brief 驱动线程串行读取片内 PHY，独立报告 MDIO 事务结果。
 *  @param address PHY 地址。
 *  @param reg 当前页的寄存器编号。
 *  @param value 成功时写入寄存器值，允许为零。失败时保持不变。
 *  @return 成功为 1，控制器忙、读取超时或 PHY 无应答（全 1）为 0。
 */
int wch_eth_phy_read(uint16_t address, uint16_t reg, uint16_t *value);

/** @brief 在驱动线程中配置内置 10/100M PHY 和 MAC。调用前应屏蔽 ETH 中断。
 *  @param mac 本机 6 字节 MAC 地址。
 *  @return 成功返回 1，复位或 PHY 配置失败返回 0。成功后由驱动重新登记描述符。
 */
int wch_eth_init(const unsigned char mac[6]);

/** @brief 在驱动屏蔽中断后复位 ETH 外设，停止 DMA 访问包池。 */
void wch_eth_stop(void);

/** @brief 在驱动线程中约每 10 ms 调用一次，串行推进协商和异常恢复，不占用硬件定时器。
 *  @return 1 表示链路已建立，0 表示等待，-1 表示需要驱动重置 MAC 和描述符。
 */
int wch_eth_link(void);

#endif
