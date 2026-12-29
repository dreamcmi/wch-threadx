/**
 * SPDX-License-Identifier: Apache-2.0
 * @file nx_example_common.h
 * @brief NetX Duo 示例公共辅助层：统一抽象 WCH ETH 与 RAM 虚拟驱动、双包池配置与常用格式化工具。
 * @details 独立 NetX Crypto 示例（定义 NX_CRYPTO_STANDALONE_ENABLE）不包含 IP 协议栈，
 *          本头文件自动跳过 IP 相关声明，确保 common 源码在所有 NetX 示例中均可编译。
 */
#ifndef NX_EXAMPLE_COMMON_H
#define NX_EXAMPLE_COMMON_H

#include "example_common.h"

#ifndef NX_CRYPTO_STANDALONE_ENABLE

#include "nx_api.h"

#ifdef WCH_NETX_USE_RAM_DRIVER
/** @brief NetX Duo 官方 RAM 虚拟以太网驱动入口（适合无网口芯片与离线协议学习）。 */
extern VOID _nx_ram_network_driver(NX_IP_DRIVER *driver_req_ptr);
/** @brief RAM 虚拟驱动无需专用 DMA 段修饰。 */
#define NX_EXAMPLE_DMA
#define NX_EXAMPLE_DRIVER_NAME "RAM"
#else
#include "netx_driver.h"
/** @brief 真实 WCH ETH 驱动要求主包池位于 DMA 可达区域（H417 V5F 映射到 .eth_dma）。 */
#define NX_EXAMPLE_DMA WCH_NETX_DMA
#define NX_EXAMPLE_DRIVER_NAME "WCH_ETH"
#endif

/* 按目标芯片 RAM 与驱动模式选择紧凑默认值，同时兼容 32 KiB 单核与 256 KiB 双核 H417。 */
#ifndef NX_EX_PAYLOAD_SIZE
#ifdef WCH_NETX
#define NX_EX_PAYLOAD_SIZE WCH_NETX_PAYLOAD
#elif defined(WCH_RAM_KB) && (WCH_RAM_KB <= 32)
#define NX_EX_PAYLOAD_SIZE 640u
#else
#define NX_EX_PAYLOAD_SIZE 1536u
#endif
#endif

#ifndef NX_EX_PACKET_COUNT
#if defined(Core_V3F) || defined(Core_V5F)
#ifdef WCH_NETX
/* H417 ETH 驱动要求主包池数量大于 RX 槽数，24 包同时兼顾性能与 .eth_dma 空间。 */
#define NX_EX_PACKET_COUNT 24u
#else
#define NX_EX_PACKET_COUNT 16u
#endif
#elif defined(WCH_RAM_KB) && (WCH_RAM_KB <= 32)
#define NX_EX_PACKET_COUNT 8u
#else
#define NX_EX_PACKET_COUNT 16u
#endif
#endif

/** @brief 单个主包池槽位占用的总字节数（包头 + 负载）。 */
#define NX_EX_PACKET_STRIDE (sizeof(NX_PACKET) + (NX_EX_PAYLOAD_SIZE))

/** @brief 默认主包池总字节数。 */
#define NX_EX_POOL_BYTES ((NX_EX_PACKET_COUNT) * NX_EX_PACKET_STRIDE)

/** @brief TCP 控制辅助包池的负载与包数（双包池启用时用于 ACK/SYN 控制报文）。 */
#define NX_EX_CTRL_PAYLOAD (NX_IP_PACKET + 64u)
#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 32)
#define NX_EX_CTRL_COUNT 4u
#else
#define NX_EX_CTRL_COUNT 8u
#endif
#define NX_EX_CTRL_POOL_BYTES ((NX_EX_CTRL_COUNT) * (sizeof(NX_PACKET) + NX_EX_CTRL_PAYLOAD))

/** @brief 主包池低水位线，防止连续突发发送耗尽接收换包资源。 */
#define NX_EX_LOW_WATERMARK 2u

/** @brief 默认 ARP 缓存条目数与字节数。 */
#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 32)
#define NX_EX_ARP_ENTRIES 4u
#define NX_EX_IP_STACK_SIZE 1536u
#define NX_EX_APP_STACK_SIZE 1536u
#define NX_EX_TCP_WINDOW 2048u
#else
#define NX_EX_ARP_ENTRIES 8u
#define NX_EX_IP_STACK_SIZE 2048u
#define NX_EX_APP_STACK_SIZE 3072u
#define NX_EX_TCP_WINDOW 4096u
#endif
#define NX_EX_ARP_CACHE_SIZE (NX_EX_ARP_ENTRIES * sizeof(NX_ARP))

/** @brief 默认 IPv4 示例网络地址参数，可在具体示例或编译命令行中覆盖。 */
#ifndef NX_EX_LOCAL_IP
#define NX_EX_LOCAL_IP IP_ADDRESS(192, 168, 41, 7)
#endif
#ifndef NX_EX_SUBNET_MASK
#define NX_EX_SUBNET_MASK IP_ADDRESS(255, 255, 255, 0)
#endif
#ifndef NX_EX_GATEWAY_IP
#define NX_EX_GATEWAY_IP IP_ADDRESS(192, 168, 41, 1)
#endif
#ifndef NX_EX_PEER_IP
#define NX_EX_PEER_IP IP_ADDRESS(192, 168, 41, 8)
#endif

/** @brief NetX Duo 教学线程优先级约定（IP 线程高于普通应用线程，确保协议及时响应）。 */
enum
{
    NX_EX_IP_PRIO = 2u,
    NX_EX_APP_PRIO = 6u,
    NX_EX_WORKER_PRIO = 7u
};

/** @brief 当前构建对应的网络驱动入口指针（指向 _nx_ram_network_driver 或 wch_netx_driver）。 */
extern VOID (*const nx_example_driver_entry)(NX_IP_DRIVER *driver_req_ptr);

/** @brief 将主机字节序 IPv4 地址格式化为点分十进制字符串（不依赖重型 snprintf）。
 *  @param ip 主机字节序 IPv4 地址（如 IP_ADDRESS(192, 168, 41, 7)）。
 *  @param buf 输出字符串缓冲区，建议至少 16 字节。
 *  @param size 缓冲区字节数。
 */
void nx_example_format_ipv4(ULONG ip, char *buf, size_t size);

/** @brief 将 NetX 拆分的 48 位 MAC 地址格式化为 "xx:xx:xx:xx:xx:xx"。
 *  @param msw MAC 高 16 位。
 *  @param lsw MAC 低 32 位。
 *  @param buf 输出缓冲区，建议至少 18 字节。
 *  @param size 缓冲区字节数。
 */
void nx_example_format_mac(ULONG msw, ULONG lsw, char *buf, size_t size);

/** @brief 将常见 NetX Duo 返回码转换为简短可读字符串。
 *  @param status NetX API 状态码。
 *  @return 静态常量字符串名称。
 */
const char *nx_example_status_str(UINT status);

/** @brief 轮询一次网络链路状态；真实 WCH ETH 驱动下同时推进 PHY 协商。
 *  @param ip 目标 IP 实例。
 *  @param link_up 可选输出参数，非 NULL 时写入当前链路状态（非零表示连通）。
 *  @return NX_SUCCESS 表示轮询成功，其他值表示底层状态检查或驱动命令失败。
 */
UINT nx_example_link_poll(NX_IP *ip, ULONG *link_up);

/** @brief 周期轮询并等待链路就绪，直到链路连通或超时。
 *  @param ip 目标 IP 实例。
 *  @param timeout_ticks 最长等待 Tick 数（如 example_ms_to_ticks(5000u)）。
 *  @return NX_SUCCESS 表示链路已就绪；NX_NOT_ENABLED 表示超时仍未连通。
 */
UINT nx_example_wait_link_up(NX_IP *ip, ULONG timeout_ticks);

/** @brief 在启用低水位与双包池的构建（WCH ETH）下配置主池低水位及辅助控制包池。
 *  @details RAM 驱动构建未开启双包池宏时为空操作并直接返回 NX_SUCCESS，
 *           使各示例无需重复书写条件编译块。
 *  @param ip 目标 IP 实例。
 *  @param main_pool 主数据包池。
 *  @param ctrl_pool 辅助控制包池控制块。
 *  @param ctrl_mem 辅助控制包池静态内存。
 *  @param ctrl_mem_size 辅助控制包池字节数。
 *  @return NX_SUCCESS 表示配置成功。
 */
UINT nx_example_configure_dual_pool(NX_IP *ip, NX_PACKET_POOL *main_pool, NX_PACKET_POOL *ctrl_pool,
                                    VOID *ctrl_mem, ULONG ctrl_mem_size);

#endif /* !NX_CRYPTO_STANDALONE_ENABLE */

#endif /* NX_EXAMPLE_COMMON_H */
