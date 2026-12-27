/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx.c
 * @brief CH32V307 和 CH32V317 直连示例，使用内置 PHY 应答 ICMP、UDP 和 TCP。
 */
#ifdef WCH_NETX_V317
#define WCH_NETX_NAME "V317"
#define WCH_NETX_DEFAULT_IP IP_ADDRESS(169, 254, 31, 7)
#define PACKET_COUNT 11u
/* 避免第五个满长段挤占 RX 换包和处理对端 ACK 所需的包。 */
#define TCP_WINDOW (4u * 1460u)
#define UDP_DEPTH 5u
/* 百兆连续收发时要同时容纳 4 个 RX 槽、4 个未确认的 TCP 段和换包、应答所需的包。 */
#define APP_STACK_BYTES 1152u
#define IP_STACK_BYTES 1920u
#define TCP_STACK_BYTES 1280u
#else
#define WCH_NETX_NAME "V307"
#define WCH_NETX_DEFAULT_IP IP_ADDRESS(169, 254, 30, 7)
#define PACKET_COUNT 9u
#define TCP_WINDOW (2u * 1460u)
#define UDP_DEPTH 3u
#define APP_STACK_BYTES 2048u
#define IP_STACK_BYTES 3072u
#define TCP_STACK_BYTES 2048u
#endif
/* 直连示例只需缓存少量对端，在 32 KiB SRAM 内给控制包留出空间。 */
#define ARP_COUNT 3u

#include "../netx_echo.h"
