/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx.c
 * @brief CH32H417 直连示例，使用内置 10/100M PHY 应答 ICMP、UDP 和 TCP；
 *        AMP 模式下同步推进双核心跳握手。
 */
#include "../example.h"
#include "platform.h"

#define WCH_NETX_NAME "H417"
#define WCH_NETX_DEFAULT_IP IP_ADDRESS(169, 254, 41, 7)
/* H417 每核拥有 256 KiB 以上 SRAM，配 64 包主池、36 段 TCP 窗口（51 KiB）与 32 槽 UDP，
 * 在对端开启中断聚合的链路上也能维持 100 Mbps 全双工线速。 */
#define PACKET_COUNT 64u
#define CONTROL_COUNT 8u
#define TCP_WINDOW (36u * 1460u)
#define UDP_DEPTH 32u
#define ARP_COUNT 8u
#define APP_STACK_BYTES 2048u
#define IP_STACK_BYTES 3072u
#define TCP_STACK_BYTES 2048u
#define WCH_NETX_POLL_HOOK(link) h417_poll_hook(link)

/** @brief 记录链路通断日志；AMP 模式下以 10 ms 节拍同步维持对核握手。
 *  @param link 驱动返回的当前链路状态（非零为已连通）。
 */
static void h417_poll_hook(ULONG link)
{
    static ULONG last_link;
    if (link != last_link)
    {
        last_link = link;
        wch_log("eth link", link);
    }
#ifdef WCH_AMP
    (void)amp_poll();
#endif
}

#include "../netx_echo.h"
