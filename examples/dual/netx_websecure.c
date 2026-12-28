/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_websecure.c
 * @brief HTTPS、WS 和 WSS 回显服务。
 */
#include "netx_service.h"

#include "netx_identity.h"
#include "nx_sha1.h"
#include <string.h>

enum
{
    WAIT = 6 * NX_IP_PERIODIC_RATE,
    LIMIT = 1024
};
static NX_SECURE_TLS_SESSION session;
static NX_TCP_SOCKET plain, secure;
static TX_EVENT_FLAGS_GROUP pending;
static volatile struct
{
    ULONG ready, plain_frames, secure_frames, https, handshakes, last_error, closed;
} app_status;

typedef struct
{
    NX_TCP_SOCKET *tcp;
    NX_PACKET_POOL *pool;
    NX_PACKET *input;
    ULONG offset;
    UINT encrypted;
} stream;

/** @brief 跨 TCP 分段读取，最后保留的包由连接处理函数回收。 */
static UINT read_bytes(stream *s, UCHAR *out, ULONG length)
{
    while (length)
    {
        if (!s->input)
        {
            UINT rc = s->encrypted ? nx_secure_tls_session_receive(&session, &s->input, WAIT)
                                   : nx_tcp_socket_receive(s->tcp, &s->input, WAIT);
            if (rc)
                return rc;
            if (!s->input || !s->input->nx_packet_length)
                return NX_INVALID_PACKET;
            s->offset = 0;
        }
        ULONG n = s->input->nx_packet_length - s->offset, copied;
        if (n > length)
            n = length;
        UINT rc = nx_packet_data_extract_offset(s->input, s->offset, out, n, &copied);
        if (rc || copied != n)
            return NX_INVALID_PACKET;
        s->offset += n;
        if (s->offset == s->input->nx_packet_length)
        {
            nx_packet_release(s->input);
            s->input = NX_NULL;
        }
        out += n;
        length -= n;
    }
    return NX_SUCCESS;
}

/** @brief 按底层连接类型预留头部，成功发送后传递所有权。 */
static UINT send_bytes(stream *s, const void *data, ULONG count)
{
    NX_PACKET *p;
    UINT rc = s->encrypted ? nx_secure_tls_packet_allocate(&session, s->pool, &p, WAIT)
                           : nx_packet_allocate(s->pool, &p, NX_TCP_PACKET, WAIT);
    if (rc)
        return rc;
    rc = nx_packet_data_append(p, (VOID *)data, count, s->pool, WAIT);
    if (!rc)
        rc = s->encrypted ? nx_secure_tls_session_send(&session, p, WAIT)
                          : nx_tcp_socket_send(s->tcp, p, WAIT);
    if (rc)
        nx_packet_release(p);
    return rc;
}

/** @brief 对比 HTTP 英文字段，不依赖本地字符集。 */
static int equal_ascii(const char *s, const char *v)
{
    while (*s && *v)
    {
        char c = *s++;
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
        if (c != *v++)
            return 0;
    }
    return !*s && !*v;
}

/** @brief 处理 RFC 6455 的文本、二进制、分片、Ping/Pong 和关闭帧。 */
static UINT frames(stream *s)
{
    UCHAR buf[LIMIT + 4], control[127], head[4], mask[4];
    UINT used = 0, opcode = 0;
    for (;;)
    {
        UINT rc = read_bytes(s, head, 2);
        if (rc)
            return rc;
        UINT code = head[0] & 15, fin = head[0] & 128, n = head[1] & 127;
        if ((head[0] & 0x70) || !(head[1] & 128) || n == 127 || (code >= 8 && (!fin || n > 125)))
            return NX_INVALID_PACKET;
        if (n == 126)
        {
            rc = read_bytes(s, head + 2, 2);
            if (rc)
                return rc;
            n = (head[2] << 8) | head[3];
            if (n < 126)
                return NX_INVALID_PACKET;
        }
        if (code < 8 && (n > LIMIT - used || code > 2 || (!code) != !!opcode))
            return NX_INVALID_PACKET;
        if (code > 10 || (code == 8 && n == 1))
            return NX_INVALID_PACKET;
        UCHAR *data = code >= 8 ? control + 2 : buf + 4 + used;
        rc = read_bytes(s, mask, 4);
        if (!rc)
            rc = read_bytes(s, data, n);
        if (rc)
            return rc;
        for (UINT i = 0; i < n; i++)
            data[i] ^= mask[i % 4];
        if (code >= 8)
        {
            if (code == 10)
                continue;
            control[0] = code == 9 ? 0x8a : 0x88;
            control[1] = (UCHAR)n;
            rc = send_bytes(s, control, n + 2);
            if (rc || code == 8)
                return rc;
            continue;
        }
        if (code)
            opcode = code;
        used += n;
        if (!fin)
            continue;
        UINT start = used < 126 ? 2 : 0;
        buf[start] = (UCHAR)(128 | opcode);
        if (!start)
        {
            buf[1] = 126;
            buf[2] = (UCHAR)(used >> 8);
        }
        buf[3] = (UCHAR)used;
        rc = send_bytes(s, buf + start, used + 4 - start);
        if (rc)
            return rc;
        if (s->encrypted)
            ++app_status.secure_frames;
        else
            ++app_status.plain_frames;
        used = opcode = 0;
    }
}

/** @brief 同一端口支持 GET / 和 GET /echo 升级，限制请求头和消息长度。 */
static UINT serve(stream *s)
{
    char request[1536];
    UINT n = 0;
    while (n + 1 < sizeof(request))
    {
        UINT rc = read_bytes(s, (UCHAR *)request + n, 1);
        if (rc)
            return rc;
        if (!request[n++])
            return NX_INVALID_PACKET;
        if (n >= 4 && !memcmp(request + n - 4, "\r\n\r\n", 4))
            break;
    }
    if (n < 4 || memcmp(request + n - 4, "\r\n\r\n", 4))
        return NX_INVALID_PACKET;
    request[n] = 0;
    if (!strncmp(request, "GET / HTTP/1.1\r\n", 16))
    {
        static const char response[] =
            "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 4\r\nConnection: "
            "close\r\n\r\nH417";
        UINT rc = send_bytes(s, response, sizeof(response) - 1);
        if (!rc && s->encrypted)
            ++app_status.https;
        return rc;
    }
    char *line = strstr(request, "\r\n");
    *line = 0;
    if (strcmp(request, "GET /echo HTTP/1.1"))
        return NX_INVALID_PACKET;
    char *key = NX_NULL;
    UINT version = 0, upgrade = 0, connection = 0;
    for (line += 2; *line != '\r';)
    {
        char *end = strstr(line, "\r\n");
        if (!end)
            return NX_INVALID_PACKET;
        *end = 0;
        char *v = strchr(line, ':');
        if (!v)
            return NX_INVALID_PACKET;
        *v++ = 0;
        while (*v == ' ' || *v == '\t')
            ++v;
        if (equal_ascii(line, "sec-websocket-key"))
            key = v;
        if (equal_ascii(line, "sec-websocket-version"))
            version = !strcmp(v, "13");
        if (equal_ascii(line, "upgrade"))
            upgrade = equal_ascii(v, "websocket");
        if (equal_ascii(line, "connection"))
        {
            do
            {
                while (*v == ' ' || *v == '\t')
                    ++v;
                char *next = strchr(v, ',');
                if (next)
                    *next++ = 0;
                if (equal_ascii(v, "upgrade"))
                    connection = 1;
                v = next;
            } while (v);
        }
        line = end + 2;
    }
    if (!key || strlen(key) != 24 || !version || !upgrade || !connection)
        return NX_INVALID_PACKET;
    NX_SHA1 sha;
    UCHAR hash[20], nonce[18];
    UINT count;
    if (_nx_utility_base64_decode((UCHAR *)key, 24, nonce, sizeof(nonce), &count) || count != 16)
        return NX_INVALID_PACKET;
    UINT rc = _nx_sha1_initialize(&sha);
    if (!rc)
        rc = _nx_sha1_update(&sha, (UCHAR *)key, 24);
    if (!rc)
        rc = _nx_sha1_update(&sha, (UCHAR *)"258EAFA5-E914-47DA-95CA-C5AB0DC85B11", 36);
    if (!rc)
        rc = _nx_sha1_digest_calculate(&sha, hash);
    UCHAR response[192] = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: "
                          "Upgrade\r\nSec-WebSocket-Accept: ";
    n = (UINT)strlen((CHAR *)response);
    if (!rc)
        rc = _nx_utility_base64_encode(hash, 20, response + n, sizeof(response) - n - 4, &count);
    if (rc)
        return rc;
    memcpy(response + n + count, "\r\n\r\n", 4);
    rc = send_bytes(s, response, n + count + 4);
    return rc ? rc : frames(s);
}

/** @brief 收到 SYN 后 NetX 仍处于 LISTEN，利用监听回调唤醒服务线程。 */
static void incoming(NX_TCP_SOCKET *tcp, UINT port)
{
    (void)tcp;
    tx_event_flags_set(&pending, port == 443 ? 2 : 1, TX_OR);
}

/** @brief 每次关闭后重新监听，TLS 记录缓冲区串行复用。 */
static UINT accept_one(NX_IP *ip, NX_PACKET_POOL *pool, NX_TCP_SOCKET *tcp, UINT port)
{
    UINT rc = nx_tcp_server_socket_accept(tcp, WAIT);
    if (!rc)
    {
        stream s = {tcp, pool, NX_NULL, 0, port == 443};
        if (s.encrypted)
        {
            rc = nx_secure_tls_session_start(&session, tcp, WAIT);
            if (!rc)
                ++app_status.handshakes;
        }
        if (!rc)
            rc = serve(&s);
        if (s.input)
            nx_packet_release(s.input);
        if (s.encrypted)
            nx_secure_tls_session_end(&session, NX_IP_PERIODIC_RATE);
        nx_tcp_socket_disconnect(tcp, NX_IP_PERIODIC_RATE);
        if (rc)
            app_status.last_error = rc;
        else
            ++app_status.closed;
    }
    nx_tcp_server_socket_unaccept(tcp);
    rc = nx_tcp_server_socket_relisten(ip, port, tcp);
    return rc == NX_CONNECTION_PENDING ? NX_SUCCESS : rc;
}

/** @brief 在独立 TCP 端口提供 WS 与 TLS 1.3 上的 HTTPS、WSS。 */
void netx_service(NX_IP *ip, NX_PACKET_POOL *pool)
{
    static UINT initialized;
    if (!initialized)
    {
        nx_secure_tls_initialize();
        if (tx_event_flags_create(&pending, "HTTP"))
            return;
        initialized = 1;
    }
    UINT rc = nx_secure_tls_session_create(&session, &methods, metadata, sizeof(metadata));
    if (rc)
        goto failed;
    rc = load_identity(&session);
    if (!rc)
        rc = nx_secure_tls_local_certificate_add(&session, &local_certificate);
    if (!rc)
        rc =
            nx_secure_tls_session_packet_buffer_set(&session, record_buffer, sizeof(record_buffer));
    if (!rc)
        rc = nx_tcp_socket_create(ip, &plain, "ws", NX_IP_NORMAL, NX_DONT_FRAGMENT, 64, 8192,
                                  NX_NULL, NX_NULL);
    if (rc)
        goto close_session;
    rc = nx_tcp_socket_create(ip, &secure, "wss", NX_IP_NORMAL, NX_DONT_FRAGMENT, 64, 8192, NX_NULL,
                              NX_NULL);
    if (rc)
        goto close_plain;
    ULONG mask;
    tx_event_flags_get(&pending, 3, TX_OR_CLEAR, &mask, TX_NO_WAIT);
    rc = nx_tcp_server_socket_listen(ip, 8080, &plain, 1, incoming);
    if (!rc)
        rc = nx_tcp_server_socket_listen(ip, 443, &secure, 1, incoming);
    if (!rc)
        app_status.ready = 1;
    while (!rc && netx_service_link_up())
    {
        if (tx_event_flags_get(&pending, 3, TX_OR_CLEAR, &mask, NX_IP_PERIODIC_RATE))
            continue;
        if (mask & 1)
            rc = accept_one(ip, pool, &plain, 8080);
        if (!rc && (mask & 2))
            rc = accept_one(ip, pool, &secure, 443);
    }
    app_status.ready = 0;
    nx_tcp_server_socket_unlisten(ip, 443);
    nx_tcp_server_socket_unlisten(ip, 8080);
    nx_tcp_socket_delete(&secure);
close_plain:
    nx_tcp_socket_delete(&plain);
close_session:
    nx_secure_tls_session_delete(&session);
failed:
    netx_service_log("web", rc);
    if (rc)
        app_status.last_error = rc;
}
