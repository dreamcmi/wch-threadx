/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_service.h
 * @brief H417 的 NetX Duo 应用服务接口。传入的 IP 和主包池在整个示例运行期有效。
 */
#ifndef WCH_NETX_SERVICE_H
#define WCH_NETX_SERVICE_H

#include "netx_driver.h"

/** @brief 在独立服务线程内运行，可阻塞。返回前应清理服务对象，框架会在链路可用时重试。
 *  @param ip 已启用 IPv4、ICMP、UDP 和 TCP 的接口。
 *  @param pool 驱动与应用共用的主包池。
 */
void netx_service(NX_IP *ip, NX_PACKET_POOL *pool);

/** @brief 获取最近一次 PHY 轮询结果，不阻塞。
 *  @return 链路已连接时非零。
 */
UINT netx_service_link_up(void);

/** @brief 从线程上下文报告服务事件。AMP 模式可通过调试器读取最后一个事件。
 *  @param event 常驻的事件名。
 *  @param value 状态或计数值。
 */
void netx_service_log(const char *event, ULONG value);

#endif
