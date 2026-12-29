/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo HTTP Client 示例：演示 GET 请求与带 JSON 正文的 POST 请求及响应头/体读取。
 */
#include "nx_example_common.h"
#include "nx_web_http_client.h"

#define TAG "NX_HTTP_CLI"

#ifndef HTTP_DEMO_SERVER_PORT
#define HTTP_DEMO_SERVER_PORT 80u
#endif

static TX_THREAD g_app_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_app_stack[NX_EX_APP_STACK_SIZE];

static NX_PACKET_POOL g_pool;
static EXAMPLE_STACK_ALIGN NX_EXAMPLE_DMA UCHAR g_pool_area[NX_EX_POOL_BYTES];

#ifdef NX_ENABLE_DUAL_PACKET_POOL
static NX_PACKET_POOL g_ctrl_pool;
static EXAMPLE_STACK_ALIGN UCHAR g_ctrl_pool_area[NX_EX_CTRL_POOL_BYTES];
#else
static NX_PACKET_POOL g_ctrl_pool;
static UCHAR g_ctrl_pool_area[1];
#endif

static NX_IP g_ip;
static EXAMPLE_STACK_ALIGN UCHAR g_ip_stack[NX_EX_IP_STACK_SIZE];
static _Alignas(4) UCHAR g_arp_cache[NX_EX_ARP_CACHE_SIZE];
static NX_WEB_HTTP_CLIENT g_http_client;

/** @brief HTTP 响应头解析回调：打印关键头部字段（如 Content-Type、Content-Length）。 */
static VOID on_http_response_header(NX_WEB_HTTP_CLIENT *client_ptr, CHAR *field_name,
                                    UINT field_name_length, CHAR *field_value,
                                    UINT field_value_length)
{
    EXAMPLE_UNUSED(client_ptr);
    CHAR name_buf[32];
    CHAR val_buf[48];
    UINT nlen = (field_name_length < sizeof(name_buf) - 1u) ? field_name_length
                                                            : (UINT)(sizeof(name_buf) - 1u);
    UINT vlen = (field_value_length < sizeof(val_buf) - 1u) ? field_value_length
                                                            : (UINT)(sizeof(val_buf) - 1u);
    memcpy(name_buf, field_name, nlen);
    name_buf[nlen] = '\0';
    memcpy(val_buf, field_value, vlen);
    val_buf[vlen] = '\0';
    EXAMPLE_LOG_INFO(TAG, "hdr %s: %s", name_buf, val_buf);
}

/** @brief 读取 HTTP 响应并打印预览，只有正常读完非空正文才返回成功。 */
static UINT read_http_response_body(const char *op_name, ULONG *total_bytes)
{
    *total_bytes = 0u;
    UINT preview_logged = NX_FALSE;
    for (;;)
    {
        NX_PACKET *rx_pkt = NX_NULL;
        UINT rc = nx_web_http_client_response_body_get(&g_http_client, &rx_pkt,
                                                       example_ms_to_ticks(2000u));
        if (rc != NX_SUCCESS && rc != NX_WEB_HTTP_GET_DONE)
        {
            return rc;
        }
        if (rx_pkt != NX_NULL)
        {
            ULONG len = rx_pkt->nx_packet_length;
            if (preview_logged == NX_FALSE && len != 0u)
            {
                CHAR preview[64];
                ULONG copied = 0u;
                ULONG take = len < sizeof(preview) ? len : (ULONG)(sizeof(preview) - 1u);
                UINT ext = nx_packet_data_extract_offset(rx_pkt, 0u, preview, take, &copied);
                if (ext != NX_SUCCESS || copied != take)
                {
                    EXAMPLE_CHECK(nx_packet_release(rx_pkt));
                    return ext != NX_SUCCESS ? ext : NX_SIZE_ERROR;
                }
                preview[copied] = '\0';
                preview_logged = NX_TRUE;
                EXAMPLE_LOG_INFO(TAG, "%s body preview: %s", op_name, preview);
            }
            *total_bytes += len;
            EXAMPLE_CHECK(nx_packet_release(rx_pkt));
        }
        if (rc == NX_WEB_HTTP_GET_DONE)
        {
            return *total_bytes != 0u ? NX_SUCCESS : NX_SIZE_ERROR;
        }
    }
}

/** @brief 发送一次 HTTP GET 请求并读取响应。 */
static void demo_http_get(NXD_ADDRESS *server_ip, CHAR *host_str)
{
    EXAMPLE_CHECK(nx_web_http_client_create(&g_http_client, "wch_http_get", &g_ip, &g_pool,
                                            NX_EX_TCP_WINDOW));
    EXAMPLE_CHECK(
        nx_web_http_client_response_header_callback_set(&g_http_client, on_http_response_header));

    UINT rc = nx_web_http_client_get_start(&g_http_client, server_ip, HTTP_DEMO_SERVER_PORT,
                                           "/index.html", host_str, NX_NULL, NX_NULL,
                                           example_ms_to_ticks(3000u));
    ULONG bytes = 0u;
    if (rc == NX_SUCCESS)
    {
        rc = read_http_response_body("GET", &bytes);
    }
    if (rc == NX_SUCCESS)
    {
        EXAMPLE_LOG_INFO(TAG, "GET /index.html done (%lu B)", bytes);
    }
    else
    {
        EXAMPLE_LOG_WARN(TAG, "GET /index.html failed (0x%x, %lu B)", rc, bytes);
    }
    EXAMPLE_CHECK(nx_web_http_client_delete(&g_http_client));
}

/** @brief 发送一次带 JSON 正文的 HTTP POST 请求并读取响应。 */
static void demo_http_post(NXD_ADDRESS *server_ip, CHAR *host_str)
{
    static CHAR json_body[] = "{\"board\":\"wch\",\"metric\":42}";
    const UINT body_len = (UINT)(sizeof(json_body) - 1u);

    EXAMPLE_CHECK(nx_web_http_client_create(&g_http_client, "wch_http_post", &g_ip, &g_pool,
                                            NX_EX_TCP_WINDOW));
    EXAMPLE_CHECK(
        nx_web_http_client_response_header_callback_set(&g_http_client, on_http_response_header));

    UINT rc = nx_web_http_client_connect(&g_http_client, server_ip, HTTP_DEMO_SERVER_PORT,
                                         example_ms_to_ticks(3000u));
    if (rc == NX_SUCCESS)
    {
        rc = nx_web_http_client_request_initialize(&g_http_client, NX_WEB_HTTP_METHOD_POST,
                                                   "/api/report", host_str, body_len, NX_FALSE,
                                                   NX_NULL, NX_NULL, example_ms_to_ticks(2000u));
    }
    if (rc == NX_SUCCESS)
    {
        rc = nx_web_http_client_request_header_add(&g_http_client, "Content-Type", 12u,
                                                   "application/json", 16u,
                                                   example_ms_to_ticks(1000u));
    }
    if (rc == NX_SUCCESS)
    {
        rc = nx_web_http_client_request_send(&g_http_client, example_ms_to_ticks(2000u));
    }
    if (rc == NX_SUCCESS)
    {
        NX_PACKET *body_pkt = NX_NULL;
        rc = nx_web_http_client_request_packet_allocate(&g_http_client, &body_pkt,
                                                        example_ms_to_ticks(1000u));
        if (rc == NX_SUCCESS)
        {
            rc = nx_packet_data_append(body_pkt, json_body, body_len, &g_pool,
                                       example_ms_to_ticks(1000u));
            if (rc == NX_SUCCESS)
            {
                rc = nx_web_http_client_request_packet_send(&g_http_client, body_pkt, NX_FALSE,
                                                            example_ms_to_ticks(2000u));
            }
            if (rc != NX_SUCCESS)
            {
                EXAMPLE_CHECK(nx_packet_release(body_pkt));
            }
        }
    }

    ULONG bytes = 0u;
    if (rc == NX_SUCCESS)
    {
        rc = read_http_response_body("POST", &bytes);
    }
    if (rc == NX_SUCCESS)
    {
        EXAMPLE_LOG_INFO(TAG, "POST /api/report done (%lu B)", bytes);
    }
    else
    {
        EXAMPLE_LOG_WARN(TAG, "POST /api/report failed (0x%x, %lu B)", rc, bytes);
    }
    EXAMPLE_CHECK(nx_web_http_client_delete(&g_http_client));
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char host_str[20];

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "http_cli_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "http_cli_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    NXD_ADDRESS server_ip;
    server_ip.nxd_ip_version = NX_IP_VERSION_V4;
    server_ip.nxd_ip_address.v4 = NX_EX_PEER_IP;
    nx_example_format_ipv4(NX_EX_PEER_IP, host_str, sizeof(host_str));

    ULONG round = 0u;
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);
        if (link_up != NX_FALSE)
        {
            ++round;
            demo_http_get(&server_ip, host_str);
            demo_http_post(&server_ip, host_str);
            example_platform_heartbeat(round);
        }

        for (UINT i = 0u; i < 150u; ++i)
        {
            (void)nx_example_link_poll(&g_ip, NULL);
            (void)tx_thread_sleep(example_ms_to_ticks(20u));
        }
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_http_cli", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
