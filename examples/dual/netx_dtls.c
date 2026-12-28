/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_dtls.c
 * @brief H417 使用 DTLS 1.2 客户端发送短报文并读取回显。
 */
#include "netx_service.h"
#include "netx_peer.h"
#include "nx_secure_dtls_api.h"

enum
{
    PORT = 4444,
    TIMEOUT = 12 * NX_IP_PERIODIC_RATE
};
static NX_SECURE_DTLS_SESSION session;
static NX_UDP_SOCKET udp;
static volatile struct
{
    ULONG attempts, received, status, stage, version, checks;
} dtls_status;

/** @brief 在已建立的会话中交换一条数据报，成功发送时由协议栈接管包。 */
static UINT exchange(NX_PACKET_POOL *pool)
{
    NX_PACKET *packet;
    static CHAR text[] = "hello from H417";
    UINT status = nx_secure_dtls_packet_allocate(&session, pool, &packet, TIMEOUT);
    if (status)
        return status;
    status = nx_packet_data_append(packet, text, sizeof(text) - 1, pool, TIMEOUT);
    if (!status)
        status = nx_secure_dtls_session_send(&session, packet, &peer, PORT);
    if (status)
    {
        nx_packet_release(packet);
        return status;
    }
    dtls_status.stage = 5;
    status = nx_secure_dtls_session_receive(&session, &packet, TIMEOUT);
    if (!status)
    {
        UCHAR reply[sizeof(text)];
        ULONG size;
        status = nx_packet_data_extract_offset(packet, 0, reply, sizeof(reply), &size);
        if (!status && (packet->nx_packet_length != sizeof(text) - 1 || size != sizeof(text) - 1 ||
                        memcmp(text, reply, size)))
            status = NX_INVALID_PACKET;
        nx_packet_release(packet);
        if (!status)
            ++dtls_status.received;
    }
    return status;
}

/** @brief 一次握手对应一个 UDP 源端口，失败后释放会话再重试。 */
static UINT connect_peer(NX_PACKET_POOL *pool)
{
    static _Alignas(16) UCHAR remote[4096];
    dtls_status.stage = 2;
    UINT status =
        nx_secure_dtls_session_create(&session, &methods, metadata, sizeof(metadata), record_buffer,
                                      sizeof(record_buffer), 1, remote, sizeof(remote));
    if (status)
        return status;
    NX_SECURE_TLS_SESSION *tls = &session.nx_secure_dtls_tls_session;
    status = trust_peer(tls);
    if (!status)
    {
        dtls_status.stage = 3;
        status = nx_secure_dtls_client_session_start(&session, &udp, &peer, PORT, TIMEOUT);
        if (!status)
        {
            dtls_status.stage = 4;
            dtls_status.version = tls->nx_secure_tls_protocol_version;
            status = exchange(pool);
            nx_secure_dtls_session_end(&session, NX_IP_PERIODIC_RATE);
        }
    }
    nx_secure_dtls_session_delete(&session);
    return status;
}

/** @brief 网络就绪后由服务线程调用。 */
void netx_service(NX_IP *ip, NX_PACKET_POOL *pool)
{
    static UINT initialized;
    if (!initialized)
    {
        nx_secure_tls_initialize();
        initialized = 1;
    }
    ++dtls_status.attempts;
    dtls_status.stage = 1;
    UINT status = nx_udp_socket_create(ip, &udp, "dtls", NX_IP_NORMAL, NX_DONT_FRAGMENT,
                                       NX_IP_TIME_TO_LIVE, 8);
    if (!status)
    {
        status = nx_udp_socket_bind(&udp, NX_ANY_PORT, TIMEOUT);
        if (!status)
        {
            status = connect_peer(pool);
            nx_udp_socket_unbind(&udp);
        }
        nx_udp_socket_delete(&udp);
    }
    dtls_status.status = status;
    dtls_status.checks = peer_checks;
    netx_service_log("dtls", status);
    tx_thread_sleep(4 * NX_IP_PERIODIC_RATE);
}
