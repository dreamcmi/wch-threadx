/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_addons.c
 * @brief CH32H417 直连示例，HTTP 状态页、DNS 查询、SNTP 校时和 MQTT 消息回显。
 */
#include "../example.h"
#include "netx_service.h"
#include "nx_web_http_server.h"
#include "nxd_dns.h"
#include "nxd_mqtt_client.h"
#include "nxd_sntp_client.h"
#include <stdio.h>
#include <string.h>

#define MQTT_ID "wch-h417"
#define MQTT_INPUT "wch/h417/in"
#define MQTT_OUTPUT "wch/h417/out"
#define MQTT_RECEIVED 1u
#define MQTT_CLOSED 2u

static NX_WEB_HTTP_SERVER web;
static NX_DNS dns;
static NX_SNTP_CLIENT sntp;
static NXD_MQTT_CLIENT mqtt;
static TX_THREAD dns_thread;
static TX_EVENT_FLAGS_GROUP mqtt_events;
static _Alignas(16) UCHAR web_stack[6144];
static _Alignas(16) UCHAR dns_stack[4096];
static _Alignas(16) UCHAR mqtt_stack[6144];

/* 各 32 位字段仅由所属服务写入，HTTP 线程只读。计数从本次上电开始累加。 */
static volatile ULONG requests;
static volatile ULONG dns_address, dns_answers, dns_status;
static volatile ULONG sntp_seconds, sntp_updates;
static volatile ULONG mqtt_connected, mqtt_echoes, mqtt_status;

static const CHAR index_html[] =
    "<!doctype html><html lang=zh-CN><meta charset=utf-8>"
    "<meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>CH32H417 · NetX Duo</title>"
    "<style>body{max-width:32em;margin:8vh auto;padding:1em;font:1em system-ui;"
    "color:#16344d}pre{background:#eaf4f8;padding:1em;line-height:2;white-space:pre-wrap}</style>"
    "<h1>CH32H417</h1><p>NetX Duo · 直连状态</p>"
    "<pre id=data>正在读取…</pre><a href=/status.json>查看 JSON</a>"
    "<script>async function show(){let out=document.getElementById('data');"
    "try{let s=await (await fetch('/status.json')).json();"
    "let t=s.sntp_updates?new Date((s.sntp_seconds-2208988800)*1000).toLocaleString():'等待校时';"
    "out.textContent=`HTTP 请求  ${s.requests} 次\\n"
    "DNS 最近结果  broker.test → ${s.dns_answers?s.dns:'等待解析'}\\n"
    "SNTP 上次校时  ${t}\\n"
    "MQTT  ${s.mqtt_connected?'已连接':'未连接'} · 已回显 ${s.mqtt_echoes} 条`}"
    "catch(e){out.textContent='HTTP 连接中断，正在重试…'}"
    "setTimeout(show,3000)}show()</script></html>";

/** @brief 提供只读状态页和 JSON，所有路径都在回调中结束，不访问 FileX 介质。
 *  @param server 当前 HTTP 服务器。
 *  @param method 请求方法。
 *  @param resource 请求路径。
 *  @param request 请求包由服务器回收。
 *  @return 处理完成标志或 NetX 错误码。 */
static UINT web_request(NX_WEB_HTTP_SERVER *server, UINT method, CHAR *resource, NX_PACKET *request)
{
    CHAR json[320];
    CHAR *code = NX_WEB_HTTP_STATUS_OK;
    CHAR *type = "text/html; charset=utf-8";
    CHAR *headers = "Cache-Control: no-store\r\n";
    const CHAR *body = index_html;
    NX_PACKET *response;
    (void)request;
    requests++;
    if (method != NX_WEB_HTTP_SERVER_GET_REQUEST && method != NX_WEB_HTTP_SERVER_HEAD_REQUEST)
    {
        code = NX_WEB_HTTP_STATUS_METHOD_NOT_ALLOWED;
        headers = "Allow: GET, HEAD\r\n";
        body = "Method not allowed";
    }
    else if (strcmp(resource, "/status.json") == 0)
    {
        ULONG ip = dns_address;
        int length = snprintf(json, sizeof(json),
                              "{\"board\":\"CH32H417\",\"ticks\":%lu,\"requests\":%lu,"
                              "\"dns\":\"%lu.%lu.%lu.%lu\",\"dns_answers\":%lu,\"dns_status\":%lu,"
                              "\"sntp_seconds\":%lu,\"sntp_updates\":%lu,"
                              "\"mqtt_connected\":%lu,\"mqtt_echoes\":%lu,\"mqtt_status\":%lu}\n",
                              tx_time_get(), requests, ip >> 24, (ip >> 16) & 255u,
                              (ip >> 8) & 255u, ip & 255u, dns_answers, dns_status, sntp_seconds,
                              sntp_updates, mqtt_connected, mqtt_echoes, mqtt_status);
        if (length < 0 || (size_t)length >= sizeof(json))
            return NX_SIZE_ERROR;
        type = "application/json";
        body = json;
    }
    else if (strcmp(resource, "/") != 0)
    {
        code = NX_WEB_HTTP_STATUS_NOT_FOUND;
        body = "Not found";
    }

    UINT size = (UINT)strlen(body);
    UINT status = nx_web_http_server_callback_generate_response_header(server, &response, code,
                                                                       size, type, headers);
    if (status != NX_SUCCESS)
        return status;
    if (method != NX_WEB_HTTP_SERVER_HEAD_REQUEST)
    {
        status = nx_packet_data_append(response, (VOID *)body, size,
                                       server->nx_web_http_server_packet_pool_ptr, NX_NO_WAIT);
    }
    if (status == NX_SUCCESS)
        status = nx_web_http_server_callback_packet_send(server, response);
    if (status != NX_SUCCESS)
    {
        nx_packet_release(response);
        return status;
    }
    return NX_WEB_HTTP_CALLBACK_COMPLETED;
}

/** @brief 在独立线程内解析测试域名，DNS 超时不影响 HTTP、MQTT 和校时。
 *  @param input 未使用。 */
static void dns_run(ULONG input)
{
    (void)input;
    for (;;)
    {
        if (netx_service_link_up())
        {
            ULONG ip;
            dns_status =
                nx_dns_host_by_name_get(&dns, (UCHAR *)"broker.test", &ip, NX_IP_PERIODIC_RATE);
            if (dns_status == NX_SUCCESS)
            {
                dns_address = ip;
                dns_answers++;
            }
        }
        tx_thread_sleep(10u * NX_IP_PERIODIC_RATE);
    }
}

/** @brief SNTP 线程校时后保存 NTP 秒数，回调内不等待，也不改动硬件 RTC。
 *  @param message 服务器时间报文。
 *  @param local 客户端校正后的时间。 */
static void sntp_update(NX_SNTP_TIME_MESSAGE *message, NX_SNTP_TIME *local)
{
    (void)message;
    sntp_seconds = local->seconds;
    sntp_updates++;
}

/** @brief MQTT 回调只通知，避免在持有客户端锁时等待网络发送。 */
static void mqtt_receive(NXD_MQTT_CLIENT *client, UINT count)
{
    (void)client;
    (void)count;
    tx_event_flags_set(&mqtt_events, MQTT_RECEIVED, TX_OR);
}

/** @brief 对端关闭或保活超时后唤醒应用线程。 */
static void mqtt_closed(NXD_MQTT_CLIENT *client)
{
    (void)client;
    tx_event_flags_set(&mqtt_events, MQTT_CLOSED, TX_OR);
}

/** @brief 读空待处理队列，按原长度回显，不依赖消息末尾有 NUL。
 *  @return 成功或读写错误。消息超出 1 KiB 时由调用者断开清理队列。 */
static UINT mqtt_echo(void)
{
    UCHAR topic[64], body[1024];
    UINT topic_size, size;
    for (;;)
    {
        UINT status = nxd_mqtt_client_message_get(&mqtt, topic, sizeof(topic), &topic_size, body,
                                                  sizeof(body), &size);
        if (status == NXD_MQTT_NO_MESSAGE)
            return NX_SUCCESS;
        if (status != NXD_MQTT_SUCCESS)
            return status;
        if (topic_size != sizeof(MQTT_INPUT) - 1u || memcmp(topic, MQTT_INPUT, topic_size) != 0)
            continue;
        status = nxd_mqtt_client_publish(&mqtt, MQTT_OUTPUT, sizeof(MQTT_OUTPUT) - 1u,
                                         size ? (CHAR *)body : NX_NULL, size, NX_FALSE, 0,
                                         NX_IP_PERIODIC_RATE);
        if (status != NXD_MQTT_SUCCESS)
            return status;
        mqtt_echoes++;
    }
}

/** @brief 保持一次 MQTT 会话，使用固定的直连对端，DNS 结果仅供状态页观察。
 *  @return 连接、订阅或数据收发状态。 */
static UINT mqtt_session(void)
{
    NXD_ADDRESS peer = {.nxd_ip_version = NX_IP_VERSION_V4, .nxd_ip_address.v4 = WCH_NETX_PEER_IP};
    ULONG flags;
    const ULONG mask = MQTT_RECEIVED | MQTT_CLOSED;
    tx_event_flags_get(&mqtt_events, mask, TX_OR_CLEAR, &flags, TX_NO_WAIT);
    UINT status =
        nxd_mqtt_client_connect(&mqtt, &peer, 1883, 30, NX_TRUE, 2u * NX_IP_PERIODIC_RATE);
    if (status != NXD_MQTT_SUCCESS)
        return status;
    status = nxd_mqtt_client_subscribe(&mqtt, MQTT_INPUT, sizeof(MQTT_INPUT) - 1u, 0);
    mqtt_status = status;
    mqtt_connected = (status == NXD_MQTT_SUCCESS);
    while (status == NXD_MQTT_SUCCESS && netx_service_link_up())
    {
        if (tx_event_flags_get(&mqtt_events, mask, TX_OR_CLEAR, &flags, NX_IP_PERIODIC_RATE) !=
            TX_SUCCESS)
            continue;
        if (flags & MQTT_CLOSED)
            return NXD_MQTT_NOT_CONNECTED;
        status = mqtt_echo();
    }
    nxd_mqtt_client_disconnect(&mqtt);
    return status;
}

/** @brief 链路就绪后创建常驻服务，只有 MQTT 应用循环在当前线程运行。
 *  @param ip 已启用 TCP 和 UDP 的 NetX 实例。
 *  @param pool 所有服务共享的收发包池，寿命覆盖整个应用。 */
void netx_service(NX_IP *ip, NX_PACKET_POOL *pool)
{
    example_check(nx_web_http_server_create(&web, "H417", ip, 80, NX_NULL, web_stack,
                                            sizeof(web_stack), pool, NX_NULL, web_request));
    example_check(nx_web_http_server_start(&web));
    netx_service_log("http port", 80);

    example_check(nx_dns_create(&dns, ip, (UCHAR *)"H417"));
    example_check(nx_dns_packet_pool_set(&dns, pool));
    example_check(nx_dns_server_add(&dns, WCH_NETX_PEER_IP));
    example_check(tx_thread_create(&dns_thread, "DNS", dns_run, 0, dns_stack, sizeof(dns_stack), 7,
                                   7, TX_NO_TIME_SLICE, TX_AUTO_START));

    example_check(nx_sntp_client_create(&sntp, ip, 0, pool, NX_NULL, NX_NULL, NX_NULL));
    example_check(nx_sntp_client_set_time_update_notify(&sntp, sntp_update));
    example_check(nx_sntp_client_initialize_unicast(&sntp, WCH_NETX_PEER_IP));
    example_check(nx_sntp_client_run_unicast(&sntp));

    example_check(tx_event_flags_create(&mqtt_events, "MQTT"));
    example_check(nxd_mqtt_client_create(&mqtt, "MQTT", MQTT_ID, sizeof(MQTT_ID) - 1u, ip, pool,
                                         mqtt_stack, sizeof(mqtt_stack), 6, NX_NULL, 0));
    example_check(nxd_mqtt_client_receive_notify_set(&mqtt, mqtt_receive));
    example_check(nxd_mqtt_client_disconnect_notify_set(&mqtt, mqtt_closed));
    for (;;)
    {
        if (netx_service_link_up())
        {
            mqtt_status = mqtt_session();
            mqtt_connected = 0;
        }
        tx_thread_sleep(3u * NX_IP_PERIODIC_RATE);
    }
}
