/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_client.c
 * @brief H417 双栈网络客户端示例。
 */
#include "netx_service.h"
#include "netx_requests.h"
#include "nxd_dhcp_client.h"
#include "nxd_ftp_client.h"
#include "nxd_tftp_client.h"
#include "nx_websocket_client.h"

static NX_DHCP dhcp;
static UINT dhcp_running;
static NXD_ADDRESS peer = {.nxd_ip_version = NX_IP_VERSION_V4,
                           .nxd_ip_address.v4 = WCH_NETX_PEER_IP};
static NXD_ADDRESS peer6 = {.nxd_ip_version = NX_IP_VERSION_V6,
                            .nxd_ip_address.v6 = {0xfd000041, 0, 0, 8}};
static CHAR file_name[] = "HELLO.TXT";
static volatile struct
{
    ULONG leases, address, rounds, http, mqtt, ftp, tftp, websocket, ping6;
    ULONG http_bytes, ftp_bytes, tftp_bytes;
    ULONG http_checksum, ftp_checksum, tftp_checksum;
#ifdef WCH_NETX_UPLOAD
    ULONG ftp_put, tftp_put;
#endif
} client_status;

/** @brief 链路断开时保留 DHCP 对象，由官方客户端续租或重新获取地址。 */
static UINT acquire_address(NX_IP *ip, NX_PACKET_POOL *pool)
{
    UINT status;
    if (!dhcp_running)
    {
        status = nx_dhcp_create(&dhcp, ip, "H417");
        if (status)
            return status;
        status = nx_dhcp_packet_pool_set(&dhcp, pool);
        if (!status)
            status = nx_dhcp_start(&dhcp);
        if (status)
        {
            nx_dhcp_delete(&dhcp);
            return status;
        }
        dhcp_running = 1;
    }
    ULONG actual, addr, mask;
    status = nx_ip_status_check(ip, NX_IP_ADDRESS_RESOLVED, &actual, REQUEST_TIMEOUT);
    if (!status)
        status = nx_ip_address_get(ip, &addr, &mask);
    if (!status && addr != client_status.address)
    {
        client_status.address = addr;
        ++client_status.leases;
        netx_service_log("dhcp address", addr);
    }
    return status;
}

/** @brief 使用 ICMPv6 触发邻居发现并取得对端的回包。 */
static UINT ping6(NX_IP *ip)
{
    NX_PACKET *reply = NX_NULL;
    UINT status = nxd_icmp_ping(ip, &peer6, "H417", 4, &reply, 3 * NX_IP_PERIODIC_RATE);
    if (reply)
        nx_packet_release(reply);
    return status;
}

/** @brief 先建立 TCP，再由官方 WebSocket 客户端升级和收发文本帧。 */
static UINT websocket(NX_IP *ip, NX_PACKET_POOL *pool)
{
    static NX_TCP_SOCKET tcp;
    static NX_WEBSOCKET_CLIENT ws;
    UINT status = nx_tcp_socket_create(ip, &tcp, "ws", NX_IP_NORMAL, NX_DONT_FRAGMENT,
                                       NX_IP_TIME_TO_LIVE, 8192, NX_NULL, NX_NULL);
    if (status)
        return status;
    status = nx_tcp_client_socket_bind(&tcp, NX_ANY_PORT, REQUEST_TIMEOUT);
    if (!status)
    {
        status = nxd_tcp_client_socket_connect(&tcp, &peer, 8080, REQUEST_TIMEOUT);
        if (!status)
        {
            status = nx_websocket_client_create(&ws, (UCHAR *)"ws", ip, pool);
            if (!status)
            {
                status =
                    nx_websocket_client_connect(&ws, &tcp, (UCHAR *)"peer", 4, (UCHAR *)"/echo", 5,
                                                NX_NULL, 0, NX_NULL, 0, REQUEST_TIMEOUT);
                if (!status)
                {
                    NX_PACKET *packet;
                    status = nx_websocket_client_packet_allocate(&ws, &packet, REQUEST_TIMEOUT);
                    if (!status)
                    {
                        status = nx_packet_data_append(packet, "H417", 4, pool, REQUEST_TIMEOUT);
                        if (!status)
                            status = nx_websocket_client_send(&ws, packet,
                                                              NX_WEBSOCKET_OPCODE_TEXT_FRAME,
                                                              NX_TRUE, REQUEST_TIMEOUT);
                        if (status)
                            nx_packet_release(packet);
                    }
                    UINT code;
                    if (!status)
                        status = nx_websocket_client_receive(&ws, &packet, &code, REQUEST_TIMEOUT);
                    if (!status)
                    {
                        UCHAR text[4];
                        ULONG bytes;
                        if (code != NX_WEBSOCKET_OPCODE_TEXT_FRAME ||
                            packet->nx_packet_length != 4 ||
                            nx_packet_data_extract_offset(packet, 0, text, 4, &bytes) ||
                            bytes != 4 || memcmp(text, "H417", 4))
                            status = NX_INVALID_PACKET;
                        nx_packet_release(packet);
                    }
                    nx_websocket_client_disconnect(&ws, NX_IP_PERIODIC_RATE);
                }
                nx_websocket_client_delete(&ws);
            }
            nx_tcp_socket_disconnect(&tcp, NX_IP_PERIODIC_RATE);
        }
        nx_tcp_client_socket_unbind(&tcp);
    }
    nx_tcp_socket_delete(&tcp);
    return status;
}

#ifdef WCH_NETX_UPLOAD
/** @brief 仅在可写演示环境启用。各写一个独立文件，最后一包不足一个 TFTP 块。 */
static UINT upload(NX_PACKET_POOL *pool, NX_FTP_CLIENT *ftp, NX_TFTP_CLIENT *tftp, UINT datagram)
{
    UINT status = datagram ? nx_tftp_client_file_open(tftp, "H417T.BIN", WCH_NETX_PEER_IP,
                                                      NX_TFTP_OPEN_FOR_WRITE, REQUEST_TIMEOUT)
                           : nx_ftp_client_file_open(ftp, "H417F.BIN", NX_FTP_OPEN_FOR_WRITE,
                                                     REQUEST_TIMEOUT);
    if (status)
        return status;
    UCHAR data[512];
    for (UINT start = 0; start < 1301 && !status; start += sizeof(data))
    {
        UINT n = 1301 - start;
        if (n > sizeof(data))
            n = sizeof(data);
        for (UINT i = 0; i < n; ++i)
            data[i] = (UCHAR)('A' + (start + i) % 26);
        NX_PACKET *p;
        status = datagram ? nx_tftp_client_packet_allocate(pool, &p, REQUEST_TIMEOUT)
                          : nx_packet_allocate(pool, &p, NX_TCP_PACKET, REQUEST_TIMEOUT);
        if (status)
            break;
        status = nx_packet_data_append(p, data, n, pool, REQUEST_TIMEOUT);
        if (!status && datagram)
        {
            /* 已打开的 TFTP 写操作会接管数据包，等待 ACK 超时也不能再次释放。 */
            status = nx_tftp_client_file_write(tftp, p, REQUEST_TIMEOUT);
            continue;
        }
        if (!status)
            status = nx_ftp_client_file_write(ftp, p, REQUEST_TIMEOUT);
        if (status)
            nx_packet_release(p);
    }
    UINT close =
        datagram ? nx_tftp_client_file_close(tftp) : nx_ftp_client_file_close(ftp, REQUEST_TIMEOUT);
    return status ? status : close;
}
#endif

/** @brief 读取远端文件并逐包释放，仅保留长度和内容校验值。 */
static UINT download(NX_IP *ip, NX_PACKET_POOL *pool, UINT datagram)
{
    static NX_TFTP_CLIENT tftp;
    static NX_FTP_CLIENT ftp;
    ULONG length = 0, checksum = FNV_OFFSET;
    UINT connected = 0;
    UINT status = datagram ? nx_tftp_client_create(&tftp, "tftp", ip, pool)
                           : nx_ftp_client_create(&ftp, "ftp", ip, 8192, pool);
    if (status)
        return status;
    if (datagram)
        status = nx_tftp_client_file_open(&tftp, file_name, WCH_NETX_PEER_IP, NX_TFTP_OPEN_FOR_READ,
                                          REQUEST_TIMEOUT);
    else
    {
        status = nx_ftp_client_connect(&ftp, WCH_NETX_PEER_IP, "anonymous", "h417@example.invalid",
                                       REQUEST_TIMEOUT);
        if (!status)
        {
            connected = 1;
            status =
                nx_ftp_client_file_open(&ftp, file_name, NX_FTP_OPEN_FOR_READ, REQUEST_TIMEOUT);
        }
    }
    if (!status)
    {
        while (!status)
        {
            NX_PACKET *packet = NX_NULL;
            status = datagram ? nx_tftp_client_file_read(&tftp, &packet, REQUEST_TIMEOUT)
                              : nx_ftp_client_file_read(&ftp, &packet, REQUEST_TIMEOUT);
            if (packet &&
                (!status || status == (datagram ? NX_TFTP_END_OF_FILE : NX_FTP_END_OF_FILE)))
            {
                length += packet->nx_packet_length;
                checksum = file_checksum(checksum, packet);
                nx_packet_release(packet);
            }
        }
        UINT close = datagram ? nx_tftp_client_file_close(&tftp)
                              : nx_ftp_client_file_close(&ftp, REQUEST_TIMEOUT);
        if (status == (datagram ? NX_TFTP_END_OF_FILE : NX_FTP_END_OF_FILE))
            status = close;
    }
#ifdef WCH_NETX_UPLOAD
    UINT write = status ? status : upload(pool, &ftp, &tftp, datagram);
    if (datagram)
        client_status.tftp_put = write;
    else
        client_status.ftp_put = write;
#endif
    if (datagram)
    {
        client_status.tftp_bytes = length;
        client_status.tftp_checksum = checksum;
        nx_tftp_client_delete(&tftp);
    }
    else
    {
        client_status.ftp_bytes = length;
        client_status.ftp_checksum = checksum;
        if (connected)
            nx_ftp_client_disconnect(&ftp, REQUEST_TIMEOUT);
        nx_ftp_client_delete(&ftp);
    }
    netx_service_log(datagram ? "tftp bytes" : "ftp bytes", length);
    return status;
}

/** @brief 联网后依次访问各协议，单项服务不可达时继续其他业务。 */
void netx_service(NX_IP *ip, NX_PACKET_POOL *pool)
{
    client_status.ping6 = ping6(ip);
    netx_service_log("icmp6", client_status.ping6);
    UINT status = acquire_address(ip, pool);
    if (status)
    {
        netx_service_log("dhcp wait", status);
        return;
    }
    client_status.http = read_web(ip, pool, &peer, "peer");
    client_status.http_bytes = web_bytes;
    client_status.http_checksum = web_checksum;
    netx_service_log("http", client_status.http);
    client_status.ftp = download(ip, pool, 0);
    netx_service_log("ftp", client_status.ftp);
    client_status.tftp = download(ip, pool, 1);
    netx_service_log("tftp", client_status.tftp);
    client_status.websocket = websocket(ip, pool);
    netx_service_log("websocket", client_status.websocket);
    client_status.mqtt = exchange_mqtt(ip, pool, &peer);
    netx_service_log("mqtt", client_status.mqtt);
    ++client_status.rounds;
    tx_thread_sleep(4 * NX_IP_PERIODIC_RATE);
}
