/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_v6.c
 * @brief DHCPv6、IPv6 应用通信和双栈组播示例。
 */
#include "netx_service.h"

#include "netx_requests.h"
#include "nxd_dhcpv6_client.h"

static NX_DHCPV6 lease;
static NX_UDP_SOCKET socket6;
static _Alignas(16) UCHAR lease_stack[8192];
static NXD_ADDRESS server = {.nxd_ip_version = NX_IP_VERSION_V6,
                             .nxd_ip_address.v6 = {0xfd000041, 0, 0, 8}};
static NXD_ADDRESS group4 = {.nxd_ip_version = NX_IP_VERSION_V4,
                             .nxd_ip_address.v4 = IP_ADDRESS(239, 41, 0, 7)};
static NXD_ADDRESS group6 = {.nxd_ip_version = NX_IP_VERSION_V6,
                             .nxd_ip_address.v6 = {0xff020000, 0, 0, 0x417}};
static volatile struct
{
    ULONG rounds, setup, state, address[4], echo, igmp, mld, http, bytes, checksum, mqtt;
} app_status;

/** @brief 异步申请非临时地址，链路断开后仍由 NetX 管理租约。 */
static UINT start_client(NX_IP *ip, NX_PACKET_POOL *pool)
{
    UINT status = nx_dhcpv6_client_create(&lease, ip, "H417", pool, lease_stack,
                                          sizeof(lease_stack), NX_NULL, NX_NULL);
    if (!status)
        status = nx_dhcpv6_create_client_duid(&lease, NX_DHCPV6_DUID_TYPE_LINK_ONLY,
                                              NX_DHCPV6_CLIENT_HARDWARE_TYPE_ETHERNET, 0);
    if (!status)
        status = nx_dhcpv6_create_client_iana(&lease, 0x417, 0, 0);
    if (!status)
        status = nx_igmp_multicast_join(ip, group4.nxd_ip_address.v4);
    if (!status)
        status = nxd_ipv6_multicast_interface_join(ip, &group6, 0);
    if (!status)
        status = nx_udp_socket_create(ip, &socket6, "echo", NX_IP_NORMAL, NX_DONT_FRAGMENT, 1, 8);
    if (!status)
        status = nx_udp_socket_bind(&socket6, 4177, REQUEST_TIMEOUT);
    if (!status)
        status = nx_dhcpv6_start(&lease);
    if (!status)
        status = nx_dhcpv6_request_solicit(&lease);
    return status;
}

/** @brief 组播请求也由对端回发至相同组，序号用于识别逾期的应答。 */
static UINT echo_packet(NX_PACKET_POOL *pool, NXD_ADDRESS *target, UINT kind)
{
    NX_PACKET *p;
    UCHAR payload[] = {'H', '4', '1', '7', (UCHAR)kind, (UCHAR)app_status.rounds};
    UINT status = nx_packet_allocate(pool, &p, NX_UDP_PACKET, NX_IP_PERIODIC_RATE);
    if (status)
        return status;
    status = nx_packet_data_append(p, payload, sizeof(payload), pool, NX_IP_PERIODIC_RATE);
    if (!status)
        status = nxd_udp_socket_send(&socket6, p, target, 4178);
    if (status)
    {
        nx_packet_release(p);
        return status;
    }
    status = nx_udp_socket_receive(&socket6, &p, 2 * NX_IP_PERIODIC_RATE);
    if (!status)
    {
        ULONG n;
        UCHAR reply[sizeof(payload)];
        NXD_ADDRESS source;
        UINT port;
        status = nxd_udp_source_extract(p, &source, &port);
        if (!status && (port != 4178 || source.nxd_ip_version != target->nxd_ip_version ||
                        p->nx_packet_length != sizeof(payload) ||
                        nx_packet_data_extract_offset(p, 0, reply, sizeof(reply), &n) ||
                        n != sizeof(payload) || memcmp(payload, reply, n)))
            status = NX_INVALID_PACKET;
        nx_packet_release(p);
    }
    return status;
}

/** @brief 地址生效后使用同一 IPv6 对端执行 UDP、HTTP 和 MQTT 业务。 */
void netx_service(NX_IP *ip, NX_PACKET_POOL *pool)
{
    static UINT started;
    if (!started)
    {
        app_status.setup = start_client(ip, pool);
        netx_service_log("dhcpv6", app_status.setup);
        started = 1;
    }
    if (app_status.setup)
        return;
    app_status.state = lease.nx_dhcpv6_state;
    NXD_ADDRESS address;
    if (nx_dhcpv6_get_IP_address(&lease, &address) ||
        app_status.state != NX_DHCPV6_STATE_BOUND_TO_ADDRESS)
        return;
    /* 租约绑定后地址仍可能在做重复地址检测，只从已经生效的物理接口发起请求。 */
    NXD_ADDRESS active;
    ULONG prefix;
    UINT index, slot;
    for (slot = 0; slot < NX_MAX_IPV6_ADDRESSES; slot++)
    {
        if (nxd_ipv6_address_get(ip, slot, &active, &prefix, &index) == NX_SUCCESS && index == 0 &&
            !memcmp(address.nxd_ip_address.v6, active.nxd_ip_address.v6,
                    sizeof(address.nxd_ip_address.v6)))
            break;
    }
    if (slot == NX_MAX_IPV6_ADDRESSES)
        return;
    for (UINT i = 0; i < 4; i++)
        app_status.address[i] = address.nxd_ip_address.v6[i];
    app_status.echo = echo_packet(pool, &server, 6);
    app_status.igmp = echo_packet(pool, &group4, 4);
    app_status.mld = echo_packet(pool, &group6, 16);
    app_status.http = read_web(ip, pool, &server, "[fd00:41::8]");
    app_status.bytes = web_bytes;
    app_status.checksum = web_checksum;
    app_status.mqtt = exchange_mqtt(ip, pool, &server);
    ++app_status.rounds;
    netx_service_log("ipv6", app_status.rounds);
    tx_thread_sleep(3 * NX_IP_PERIODIC_RATE);
}
