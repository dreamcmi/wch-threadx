/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_driver.h
 * @brief WCH ETH MAC 的 NetX Duo 单接口驱动。
 */
#ifndef WCH_NETX_DRIVER_H
#define WCH_NETX_DRIVER_H

#include "nx_api.h"

/** 每包容纳 1500 字节 IP 数据、二层头、对齐空隙、FCS 及芯片所需的接收尾余量。 */
#ifndef WCH_NETX_PAYLOAD
#define WCH_NETX_PAYLOAD 1536u
#endif
/** 应用线程每 10 ms 通过 nx_ip_driver_direct_command 推进 PHY 协商。 */
#define WCH_NETX_POLL (NX_LINK_USER_COMMAND + 1u)

/** @brief 交给 nx_ip_create 的驱动入口，由 NetX Duo 在 IP 保护锁内调用。
 *  @param request 当前命令及其接口、包或返回值，指针仅在调用期间有效。
 */
void wch_netx_driver(NX_IP_DRIVER *request);

#endif
