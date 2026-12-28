/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_datagrams.c
 * @brief 基于 UDP 和 DTLS 1.2 的 CoAP 资源服务。
 */
#include "netx_service.h"

#include "netx_identity.h"
#include "nx_secure_dtls_api.h"
#include <string.h>

static NX_SECURE_DTLS_SERVER server;
static NX_SECURE_DTLS_SESSION connection;
static NX_UDP_SOCKET plain;
static TX_SEMAPHORE pending;
static volatile struct
{
    ULONG ready, handshakes, version, coap, coaps, status, errors;
} app_status;

/** @brief 解码 CoAP 选项的扩展长度或编号增量。 */
static UINT option_value(UINT *v, const UCHAR *p, UINT *pos, UINT size)
{
    if (*v < 13)
        return NX_SUCCESS;
    if (*v == 15 || *pos >= size)
        return NX_INVALID_PACKET;
    UINT first = p[(*pos)++];
    if (*v == 13)
        *v = 13 + first;
    else
    {
        if (*pos >= size)
            return NX_INVALID_PACKET;
        *v = 269 + (first << 8) + p[(*pos)++];
    }
    return NX_SUCCESS;
}

/** @brief 处理 CoAP v1 的 GET /status，保留令牌，确认型请求直接携带应答。 */
static UINT reply_to(NX_PACKET *p, UCHAR *out, ULONG *size)
{
    static USHORT next_message;
    UCHAR in[1152];
    ULONG n;
    if (p->nx_packet_length > sizeof(in) ||
        nx_packet_data_extract_offset(p, 0, in, sizeof(in), &n) || n < 4)
        return NX_INVALID_PACKET;
    UINT type = (in[0] >> 4) & 3, token = in[0] & 15;
    if (in[0] >> 6 != 1 || type > 1 || token > 8 || n < 4 + token)
        return NX_INVALID_PACKET;
    if (!in[1])
    {
        if (type || n != 4)
            return NX_INVALID_PACKET;
        memcpy(out, in, 4);
        out[0] = 0x70;
        *size = 4;
        return NX_SUCCESS;
    }
    UINT uri = 0, number = 0, code = in[1] == 1 ? 69 : 133;
    for (UINT pos = 4 + token; pos < n;)
    {
        UINT field = in[pos++];
        if (field == 255)
        {
            if (pos == n)
                return NX_INVALID_PACKET;
            break;
        }
        UINT delta = field >> 4, length = field & 15;
        if (option_value(&delta, in, &pos, n) || option_value(&length, in, &pos, n) ||
            length > n - pos || delta > 65535 - number)
            return NX_INVALID_PACKET;
        number += delta;
        if (number == 11)
            uri = (!uri && length == 6 && !memcmp(in + pos, "status", 6)) ? 1 : 2;
        else if ((number & 1) && number != 3 && number != 7 && number != 15 && number != 17)
            code = 130;
        pos += length;
    }
    if (code == 69 && uri != 1)
        code = 132;
    memcpy(out, in, 4 + token);
    out[0] = (UCHAR)((type ? 0x50 : 0x60) | token);
    out[1] = (UCHAR)code;
    if (type)
    {
        ++next_message;
        out[2] = (UCHAR)(next_message >> 8);
        out[3] = (UCHAR)next_message;
    }
    *size = 4 + token;
    if (code == 69)
    {
        out[(*size)++] = 0xc0;
        out[(*size)++] = 0xff;
        memcpy(out + *size, "H417", 4);
        *size += 4;
    }
    return NX_SUCCESS;
}

/** @brief 普通 UDP 和已认证的 DTLS 记录共用资源处理。 */
static UINT respond(NX_PACKET_POOL *pool, NX_PACKET *request, UINT secure)
{
    UCHAR buffer[32];
    ULONG length;
    NXD_ADDRESS remote;
    UINT port;
    UINT rc = secure ? NX_SUCCESS : nxd_udp_source_extract(request, &remote, &port);
    if (!rc)
        rc = reply_to(request, buffer, &length);
    nx_packet_release(request);
    if (rc)
        return rc;
    NX_PACKET *response;
    rc = secure ? nx_secure_dtls_packet_allocate(&connection, pool, &response, NX_IP_PERIODIC_RATE)
                : nx_packet_allocate(pool, &response, NX_UDP_PACKET, NX_IP_PERIODIC_RATE);
    if (rc)
        return rc;
    rc = nx_packet_data_append(response, buffer, length, pool, NX_IP_PERIODIC_RATE);
    if (!rc)
        rc = secure ? nx_secure_dtls_server_session_send(&connection, response)
                    : nxd_udp_socket_send(&plain, response, &remote, port);
    if (rc)
        nx_packet_release(response);
    else if (secure)
        ++app_status.coaps;
    else
        ++app_status.coap;
    return rc;
}

/** @brief 通知函数在 IP 线程运行，握手留给服务线程。 */
static UINT incoming(NX_SECURE_DTLS_SESSION *s, NXD_ADDRESS *address, UINT port)
{
    (void)s;
    (void)address;
    (void)port;
    return tx_semaphore_put(&pending);
}

/** @brief 会话接收使用同步等待接口。 */
static UINT received(NX_SECURE_DTLS_SESSION *s)
{
    (void)s;
    return NX_SUCCESS;
}

/** @brief 处理一条安全会话，空闲超时释放唯一会话槽。 */
static UINT serve_dtls(NX_PACKET_POOL *pool)
{
    UINT rc = nx_secure_dtls_server_session_start(&connection, 10 * NX_IP_PERIODIC_RATE);
    if (!rc)
    {
        ++app_status.handshakes;
        app_status.version = connection.nx_secure_dtls_tls_session.nx_secure_tls_protocol_version;
        while (netx_service_link_up())
        {
            NX_PACKET *p = NX_NULL;
            rc = nx_secure_dtls_session_receive(&connection, &p, 3 * NX_IP_PERIODIC_RATE);
            if (rc == NX_SECURE_TLS_CLOSE_NOTIFY_RECEIVED)
            {
                rc = NX_SUCCESS;
                break;
            }
            if (rc == NX_SECURE_TLS_ALERT_RECEIVED)
            {
                UINT level, value;
                if (!nx_secure_tls_session_alert_value_get(&connection.nx_secure_dtls_tls_session,
                                                           &level, &value) &&
                    level == NX_SECURE_TLS_ALERT_LEVEL_WARNING &&
                    value == NX_SECURE_TLS_ALERT_CLOSE_NOTIFY)
                    rc = NX_SUCCESS;
                break;
            }
            if (rc || !p)
                break;
            rc = respond(pool, p, 1);
            if (rc)
                break;
        }
    }
    nx_secure_dtls_session_end(&connection, NX_IP_PERIODIC_RATE);
    return rc;
}

/** @brief 同时提供 UDP 5683 和 DTLS 1.2 5684 的状态资源。 */
void netx_service(NX_IP *ip, NX_PACKET_POOL *pool)
{
    static UINT initialized;
    if (!initialized)
    {
        nx_secure_tls_initialize();
        initialized = 1;
    }
    UINT rc = tx_semaphore_create(&pending, "incoming", 0);
    if (rc)
        goto failed;
    rc = nx_udp_socket_create(ip, &plain, "coap", NX_IP_NORMAL, NX_DONT_FRAGMENT, 64, 8);
    if (rc)
        goto close_sem;
    rc = nx_udp_socket_bind(&plain, 5683, NX_IP_PERIODIC_RATE);
    if (rc)
        goto close_socket;
    rc = nx_secure_dtls_server_create(&server, ip, 5684, 30 * NX_IP_PERIODIC_RATE, &connection,
                                      sizeof(connection), &methods, metadata, sizeof(metadata),
                                      record_buffer, sizeof(record_buffer), incoming, received);
    if (rc)
        goto unbind;
    rc = load_identity(&connection.nx_secure_dtls_tls_session);
    if (!rc)
        rc = nx_secure_dtls_server_local_certificate_add(&server, &local_certificate, 1);
    if (!rc)
        rc = nx_secure_dtls_server_start(&server);
    if (!rc)
    {
        app_status.ready = 1;
        while (netx_service_link_up())
        {
            NX_PACKET *p;
            if (tx_semaphore_get(&pending, TX_NO_WAIT) == TX_SUCCESS)
                rc = serve_dtls(pool);
            else if (!nx_udp_socket_receive(&plain, &p, NX_IP_PERIODIC_RATE / 20))
                rc = respond(pool, p, 0);
            else
                continue;
            app_status.status = rc;
            if (rc)
                ++app_status.errors;
        }
        app_status.ready = 0;
        nx_secure_dtls_server_stop(&server);
    }
    nx_secure_dtls_server_delete(&server);
unbind:
    nx_udp_socket_unbind(&plain);
close_socket:
    nx_udp_socket_delete(&plain);
close_sem:
    tx_semaphore_delete(&pending);
failed:
    app_status.status = rc;
    netx_service_log("coap", rc);
}
