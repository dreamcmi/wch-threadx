/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_wss.c
 * @brief H417 使用官方 WebSocket 客户端访问 TLS 1.3 回显服务。
 */
#include "netx_service.h"
#include "netx_peer.h"
#include "nx_websocket_client.h"

enum
{
    WAIT = 6 * NX_IP_PERIODIC_RATE
};
static NX_TCP_SOCKET tcp;
static NX_WEBSOCKET_CLIENT ws;
static NX_SECURE_TLS_SESSION tls;
static NX_SECURE_X509_CERT remote;
static _Alignas(16) UCHAR cert_bytes[2048];
static volatile struct
{
    ULONG rounds, checks, handshakes, upgrades, echoes, status;
} app_status;

/** @brief 发送 257 字节的二进制消息，校验扩展长度、操作码和返回内容。 */
static UINT binary_echo(NX_PACKET_POOL *pool)
{
    UCHAR data[257], reply[257];
    NX_PACKET *p;
    UINT opcode;
    ULONG size;
    for (UINT i = 0; i < sizeof(data); i++)
        data[i] = (UCHAR)(i + app_status.rounds);
    UINT rc = nx_websocket_client_packet_allocate(&ws, &p, WAIT);
    if (rc)
        return rc;
    rc = nx_packet_data_append(p, data, sizeof(data), pool, WAIT);
    if (!rc)
        rc = nx_websocket_client_send(&ws, p, NX_WEBSOCKET_OPCODE_BINARY_FRAME, NX_TRUE, WAIT);
    if (rc)
    {
        nx_packet_release(p);
        return rc;
    }
    rc = nx_websocket_client_receive(&ws, &p, &opcode, WAIT);
    if (rc)
        return rc;
    if (opcode != NX_WEBSOCKET_OPCODE_BINARY_FRAME || p->nx_packet_length != sizeof(data) ||
        nx_packet_data_extract_offset(p, 0, reply, sizeof(reply), &size) || size != sizeof(reply) ||
        memcmp(reply, data, size))
        rc = NX_INVALID_PACKET;
    nx_packet_release(p);
    if (!rc)
        ++app_status.echoes;
    return rc;
}

/** @brief disconnect 只发出关闭帧，等对端也发送关闭帧后才能结束 TLS 会话。 */
static UINT close_websocket(void)
{
    UINT rc = nx_websocket_client_disconnect(&ws, NX_IP_PERIODIC_RATE);
    if (rc)
        return rc;
    NX_PACKET *packet = NX_NULL;
    UINT opcode;
    rc = nx_websocket_client_receive(&ws, &packet, &opcode, NX_IP_PERIODIC_RATE);
    if (rc == NX_WEBSOCKET_DISCONNECTED)
        return NX_SUCCESS;
    if (!rc && packet)
        nx_packet_release(packet);
    return rc ? rc : NX_INVALID_PACKET;
}

/** @brief 先验证 CA 和固定的叶证书，再发起 WebSocket 升级。 */
static UINT upgrade(NX_IP *ip, NX_PACKET_POOL *pool)
{
    UINT rc = nx_secure_tls_session_create(&tls, &methods, metadata, sizeof(metadata));
    if (rc)
        return rc;
    rc = trust_peer(&tls);
    if (!rc)
        rc = nx_secure_tls_session_packet_buffer_set(&tls, record_buffer, sizeof(record_buffer));
    if (!rc)
        rc = nx_secure_tls_remote_certificate_allocate(&tls, &remote, cert_bytes,
                                                       sizeof(cert_bytes));
    if (!rc)
        rc = nx_secure_tls_session_protocol_version_override(&tls, NX_SECURE_TLS_VERSION_TLS_1_3);
    if (!rc)
        rc = nx_secure_tls_session_start(&tls, &tcp, WAIT);
    if (!rc)
    {
        ++app_status.handshakes;
        rc = nx_websocket_client_create(&ws, (UCHAR *)"wss", ip, pool);
        if (!rc)
        {
            rc = nx_websocket_client_secure_connect(&ws, &tls, (UCHAR *)"h563.local", 10,
                                                    (UCHAR *)"/echo", 5, NX_NULL, 0, NX_NULL, 0,
                                                    WAIT);
            if (!rc)
            {
                ++app_status.upgrades;
                rc = binary_echo(pool);
                UINT close = close_websocket();
                if (!rc)
                    rc = close;
            }
            nx_websocket_client_delete(&ws);
        }
        nx_secure_tls_session_end(&tls, NX_IP_PERIODIC_RATE);
    }
    nx_secure_tls_session_delete(&tls);
    return rc;
}

/** @brief 每轮独立连接和关闭，证书和记录缓冲区在所有会话之间串行复用。 */
void netx_service(NX_IP *ip, NX_PACKET_POOL *pool)
{
    static UINT initialized;
    if (!initialized)
    {
        nx_secure_tls_initialize();
        initialized = 1;
    }
    UINT rc = nx_tcp_socket_create(ip, &tcp, "wss", NX_IP_NORMAL, NX_DONT_FRAGMENT, 64, 8192,
                                   NX_NULL, NX_NULL);
    if (!rc)
    {
        rc = nx_tcp_client_socket_bind(&tcp, NX_ANY_PORT, WAIT);
        if (!rc)
        {
            rc = nxd_tcp_client_socket_connect(&tcp, &peer, 443, WAIT);
            if (!rc)
            {
                rc = upgrade(ip, pool);
                nx_tcp_socket_disconnect(&tcp, NX_IP_PERIODIC_RATE);
            }
            nx_tcp_client_socket_unbind(&tcp);
        }
        nx_tcp_socket_delete(&tcp);
    }
    app_status.checks = peer_checks;
    app_status.status = rc;
    ++app_status.rounds;
    netx_service_log("wss", rc);
    tx_thread_sleep(3 * NX_IP_PERIODIC_RATE);
}
