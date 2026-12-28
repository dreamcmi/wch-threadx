/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_access.c
 * @brief 点对点链路示例。
 */
#include "netx_service.h"

#include "nx_ppp.h"
#include "nx_pppoe_client.h"

static NX_PPP ppp;
static NX_PPPOE_CLIENT client;
static _Alignas(16) UCHAR ppp_stack[8192], discovery_stack[8192];
static volatile struct
{
    ULONG status, id, rx, tx, errors, state, lcp, ipcp, address, ping, replies, control;
} app_status;

/** @brief PPPoE 交付的是完整的 PPP 包，停止期间不能交给未运行的 PPP 线程。 */
static void received(NX_PACKET *packet)
{
    ++app_status.rx;
    if (ppp.nx_ppp_state == NX_PPP_STOPPED || nx_ppp_packet_receive(&ppp, packet))
    {
        ++app_status.errors;
        nx_packet_release(packet);
    }
}

/** @brief 向已协商的会话递交 PPP 帧，不使用串口的逐字节接口。 */
static void transmit(NX_PACKET *packet)
{
    /* 官方发送接口在失败路径也会回收传入的包。 */
    if (nx_pppoe_client_session_packet_send(&client, packet))
        ++app_status.errors;
    else
        ++app_status.tx;
}

/** @brief 物理口 0 负责发现，成功后才附加逻辑接口并启动 LCP 和 IPCP。 */
static UINT discover(NX_IP *ip, NX_PACKET_POOL *pool)
{
    UINT rc =
        nx_ppp_create(&ppp, "PPP", ip, ppp_stack, sizeof(ppp_stack), 6, pool, NX_NULL, NX_NULL);
    if (rc)
        return rc;
    rc = nx_ppp_packet_send_set(&ppp, transmit);
    if (!rc)
        rc = nx_pppoe_client_create(&client, (UCHAR *)"H417", ip, 0, pool, discovery_stack,
                                    sizeof(discovery_stack), 7, wch_netx_driver, received);
    if (rc)
        goto remove_ppp;
    rc = nx_pppoe_client_session_connect(&client, 12 * NX_IP_PERIODIC_RATE);
    if (!rc)
    {
        ULONG msw, lsw, id;
        rc = nx_pppoe_client_session_get(&client, &msw, &lsw, &id);
        if (!rc)
        {
            app_status.id = id;
            rc = nx_ip_interface_attach(ip, "ppp", 0, 0, nx_ppp_driver);
        }
        if (!rc)
            return NX_SUCCESS;
        nx_pppoe_client_session_terminate(&client);
    }
    nx_pppoe_client_delete(&client);
remove_ppp:
    nx_ppp_delete(&ppp);
    return rc;
}

/** @brief 观察协商进度，在 PPP 接口上发送 LCP 回显和 IPv4 ICMP。 */
void netx_service(NX_IP *ip, NX_PACKET_POOL *pool)
{
    static UINT started;
    if (!started)
    {
        app_status.status = discover(ip, pool);
        netx_service_log("pppoe", app_status.status);
        if (app_status.status)
            return;
        started = 1;
    }
    app_status.state = ppp.nx_ppp_state;
    app_status.lcp = ppp.nx_ppp_lcp_state;
    app_status.ipcp = ppp.nx_ppp_ipcp_state;
    if (app_status.state != NX_PPP_ESTABLISHED)
        return;
    ULONG local, mask;
    UINT index;
    if (nx_ppp_interface_index_get(&ppp, &index) ||
        nx_ip_interface_address_get(ip, index, &local, &mask))
        return;
    app_status.address = local;
    app_status.control = nx_ppp_ping_request(&ppp, "H417", 4, 2 * NX_IP_PERIODIC_RATE);
    NX_PACKET *reply = NX_NULL;
    UCHAR *peer = ppp.nx_ppp_ipcp_peer_ip;
    ULONG destination = IP_ADDRESS(peer[0], peer[1], peer[2], peer[3]);
    app_status.ping = nx_icmp_ping(ip, destination, "PPP", 3, &reply, 2 * NX_IP_PERIODIC_RATE);
    if (!app_status.ping)
    {
        nx_packet_release(reply);
        ++app_status.replies;
    }
    netx_service_log("PPP", app_status.replies);
    tx_thread_sleep(NX_IP_PERIODIC_RATE);
}
