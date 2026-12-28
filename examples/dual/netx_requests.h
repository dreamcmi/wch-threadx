/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_requests.h
 * @brief HTTP 读取和 MQTT 发布订阅，两个客户端共用同一服务线程，按顺序使用。
 */
#ifndef WCH_NETX_REQUESTS_H
#define WCH_NETX_REQUESTS_H
#include "netx_service.h"
#include "nx_web_http_client.h"
#include "nxd_mqtt_client.h"
#include <string.h>

#define REQUEST_TIMEOUT (12u * NX_IP_PERIODIC_RATE)
static ULONG web_bytes, web_checksum;
#define FNV_OFFSET 2166136261UL

/** @brief 按实际包链逐字节计算 FNV-1a，便于与对端的文件内容比对。 */
static ULONG file_checksum(ULONG sum, const NX_PACKET *packet)
{
    for (; packet; packet = packet->nx_packet_next)
        for (const UCHAR *p = packet->nx_packet_prepend_ptr; p < packet->nx_packet_append_ptr; ++p)
            sum = (sum ^ *p) * 16777619UL;
    return sum;
}
#ifdef NX_SECURE_ENABLE
/** @brief 为一次连接配置服务器身份验证，缓冲区有效期覆盖整个连接。 */
static UINT client_security(NX_SECURE_TLS_SESSION *session);
/** @brief 适配 Web 客户端的 TLS 初始化回调。 */
static UINT web_security(NX_WEB_HTTP_CLIENT *client, NX_SECURE_TLS_SESSION *session)
{
    (void)client;
    return client_security(session);
}
/** @brief MQTT 连接复用与 Web 相同的对端信任配置。 */
static UINT mqtt_security(NXD_MQTT_CLIENT *client, NX_SECURE_TLS_SESSION *session,
                          NX_SECURE_X509_CERT *local, NX_SECURE_X509_CERT *trusted)
{
    (void)client;
    (void)local;
    (void)trusted;
    return client_security(session);
}
#endif

/** @brief 读取固定资源，逐包归还，最后一个数据包也可能带 GET_DONE。 */
static UINT read_web(NX_IP *ip, NX_PACKET_POOL *pool, NXD_ADDRESS *peer, CHAR *host)
{
    static NX_WEB_HTTP_CLIENT web;
    web_bytes = 0;
    web_checksum = FNV_OFFSET;
    UINT status = nx_web_http_client_create(&web, "web", ip, pool, 8192);
    if (status)
        return status;
#ifdef NX_SECURE_ENABLE
    status = nx_web_http_client_get_secure_start(&web, peer, 443, "/HELLO.TXT", host, NX_NULL,
                                                 NX_NULL, web_security, REQUEST_TIMEOUT);
#else
    status = nx_web_http_client_get_start(&web, peer, 80, "/HELLO.TXT", host, NX_NULL, NX_NULL,
                                          REQUEST_TIMEOUT);
#endif
    ULONG length = 0;
    while (!status && netx_service_link_up())
    {
        NX_PACKET *packet = NX_NULL;
        status = nx_web_http_client_response_body_get(&web, &packet, REQUEST_TIMEOUT);
        if (packet)
        {
            length += packet->nx_packet_length;
            web_checksum = file_checksum(web_checksum, packet);
            nx_packet_release(packet);
        }
    }
    web_bytes = length;
    netx_service_log("http bytes", length);
    UINT close = nx_web_http_client_delete(&web);
    return status == NX_WEB_HTTP_GET_DONE ? close : (status ? status : NX_NOT_CONNECTED);
}

/** @brief 订阅一个主题，发布后等待代理转发。消息与主题都按实际长度处理。 */
static UINT exchange_mqtt(NX_IP *ip, NX_PACKET_POOL *pool, NXD_ADDRESS *peer)
{
    static NXD_MQTT_CLIENT mqtt;
    static _Alignas(16) UCHAR stack[8192];
    CHAR topic[] = "wch/hello", message[] = "hello from H417";
    UINT status = nxd_mqtt_client_create(&mqtt, "mqtt", "wch-h417", 8, ip, pool, stack,
                                         sizeof(stack), 6, NX_NULL, 0);
    if (status)
        return status;
#ifdef NX_SECURE_ENABLE
    status = nxd_mqtt_client_secure_connect(&mqtt, peer, 8883, mqtt_security, 30, NX_TRUE,
                                            REQUEST_TIMEOUT);
#else
    status = nxd_mqtt_client_connect(&mqtt, peer, 1883, 30, NX_TRUE, REQUEST_TIMEOUT);
#endif
    if (!status)
    {
        status = nxd_mqtt_client_subscribe(&mqtt, topic, sizeof(topic) - 1, 0);
        if (!status)
            status = nxd_mqtt_client_publish(&mqtt, topic, sizeof(topic) - 1, message,
                                             sizeof(message) - 1, 0, 0, REQUEST_TIMEOUT);
        if (!status)
        {
            ULONG start = tx_time_get();
            UCHAR name[64], data[256];
            UINT n = 0, size = 0;
            do
            {
                tx_thread_sleep(NX_IP_PERIODIC_RATE / 20);
                status = nxd_mqtt_client_message_get(&mqtt, name, sizeof(name), &n, data,
                                                     sizeof(data), &size);
            } while (status == NXD_MQTT_NO_MESSAGE && tx_time_get() - start < REQUEST_TIMEOUT);
            if (!status && (n != sizeof(topic) - 1 || memcmp(name, topic, n) ||
                            size != sizeof(message) - 1 || memcmp(data, message, size)))
                status = NX_INVALID_PACKET;
            if (!status)
                netx_service_log("mqtt bytes", size);
        }
        nxd_mqtt_client_disconnect(&mqtt);
    }
    UINT close = nxd_mqtt_client_delete(&mqtt);
    return status ? status : close;
}
#endif
