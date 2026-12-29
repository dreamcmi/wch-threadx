/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo Web HTTP Server 示例：挂载静态 FileX RAM Disk 提供静态页面，并支持自定义 REST
 * 回调。
 */
#include "nx_example_common.h"
#include "fx_api.h"
#include "nx_web_http_server.h"

#define TAG "NX_HTTP_SRV"

extern VOID _fx_ram_driver(FX_MEDIA *media_ptr);

#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 32)
#define HTTP_SRV_STACK_SIZE 2048u
#define RAM_DISK_SECTORS 48u
#define RAM_DISK_SECTOR_SIZE 128u
#define RAM_MEDIA_BUF_SIZE 512u
#else
#define HTTP_SRV_STACK_SIZE 4096u
#define RAM_DISK_SECTORS 64u
#define RAM_DISK_SECTOR_SIZE 256u
#define RAM_MEDIA_BUF_SIZE 1024u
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

static FX_MEDIA g_ram_disk;
static _Alignas(4) UCHAR g_ram_disk_mem[RAM_DISK_SECTORS * RAM_DISK_SECTOR_SIZE];
static _Alignas(4) UCHAR g_media_cache[RAM_MEDIA_BUF_SIZE];

static NX_WEB_HTTP_SERVER g_http_server;
static EXAMPLE_STACK_ALIGN UCHAR g_http_srv_stack[HTTP_SRV_STACK_SIZE];

static volatile ULONG g_api_hits = 0u;

/** @brief 格式化并挂载静态 FileX RAM Disk，预置默认首页 index.html。 */
static void setup_ram_disk(void)
{
    fx_system_initialize();
    EXAMPLE_CHECK(fx_media_format(&g_ram_disk, _fx_ram_driver, g_ram_disk_mem, g_media_cache,
                                  sizeof(g_media_cache), "WCH_WEB", 1u, 16u, 0u, RAM_DISK_SECTORS,
                                  RAM_DISK_SECTOR_SIZE, 1u, 1u, 1u));
    EXAMPLE_CHECK(fx_media_open(&g_ram_disk, "ram_web", _fx_ram_driver, g_ram_disk_mem,
                                g_media_cache, sizeof(g_media_cache)));

    static const CHAR html[] = "<!doctype html><html><body><h1>WCH NetX HTTP Server</h1>"
                               "<p>Try <a href=\"/api/status\">/api/status</a></p></body></html>\n";
    FX_FILE file;
    EXAMPLE_CHECK(fx_file_create(&g_ram_disk, "index.html"));
    EXAMPLE_CHECK(fx_file_open(&g_ram_disk, &file, "index.html", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&file, (VOID *)(uintptr_t)html, (ULONG)(sizeof(html) - 1u)));
    EXAMPLE_CHECK(fx_file_close(&file));
}

/** @brief GET 根路径指向预置首页，/api/status 返回动态 JSON，其他路径交给 FileX。 */
static UINT http_request_notify(NX_WEB_HTTP_SERVER *server_ptr, UINT request_type, CHAR *resource,
                                NX_PACKET *packet_ptr)
{
    EXAMPLE_UNUSED(packet_ptr);

    if (request_type == NX_WEB_HTTP_SERVER_GET_REQUEST && strcmp(resource, "/") == 0)
    {
        /* NetX 将此可写资源名交给 fx_file_open()，FileX 不会自动查找目录首页。 */
        static const CHAR homepage[] = "/index.html";
        _Static_assert(sizeof(homepage) <= sizeof(server_ptr->nx_web_http_server_request_resource),
                       "NX_WEB_HTTP_MAX_RESOURCE too small for homepage");
        memcpy(resource, homepage, sizeof(homepage));
        return NX_SUCCESS;
    }

    if (request_type == NX_WEB_HTTP_SERVER_GET_REQUEST && strcmp(resource, "/api/status") == 0)
    {
        ++g_api_hits;
        static const CHAR body[] = "{\"service\":\"wch-netx-http\",\"status\":\"ok\"}\n";
        const UINT body_len = (UINT)(sizeof(body) - 1u);

        NX_PACKET *resp = NX_NULL;
        UINT rc = nx_web_http_server_callback_generate_response_header(
            server_ptr, &resp, NX_WEB_HTTP_STATUS_OK, body_len, "application/json", NX_NULL);
        if (rc != NX_SUCCESS)
        {
            return rc;
        }
        rc = nx_packet_data_append(resp, (VOID *)(uintptr_t)body, body_len,
                                   server_ptr->nx_web_http_server_packet_pool_ptr,
                                   example_ms_to_ticks(1000u));
        if (rc == NX_SUCCESS)
        {
            rc = nx_web_http_server_callback_packet_send(server_ptr, resp);
        }
        if (rc != NX_SUCCESS)
        {
            EXAMPLE_CHECK(nx_packet_release(resp));
            return rc;
        }
        EXAMPLE_LOG_INFO(TAG, "served dynamic /api/status (#%lu)", g_api_hits);
        return NX_WEB_HTTP_CALLBACK_COMPLETED;
    }

    /* 返回 NX_SUCCESS 表示继续由 NetX HTTP Server 从 FileX 介质查找静态资源（如 /index.html）。 */
    return NX_SUCCESS;
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char ip_str[20];

    setup_ram_disk();

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "http_srv_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "http_srv_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    EXAMPLE_CHECK(nx_web_http_server_create(
        &g_http_server, "wch_http_srv", &g_ip, NX_WEB_HTTP_SERVER_PORT, &g_ram_disk,
        g_http_srv_stack, sizeof(g_http_srv_stack), &g_pool, NX_NULL, http_request_notify));
    EXAMPLE_CHECK(nx_web_http_server_start(&g_http_server));

    nx_example_format_ipv4(NX_EX_LOCAL_IP, ip_str, sizeof(ip_str));
    EXAMPLE_LOG_INFO(TAG, "HTTP server running at http://%s:%u/", ip_str, NX_WEB_HTTP_SERVER_PORT);

    ULONG cycle = 0u;
    for (;;)
    {
        (void)nx_example_link_poll(&g_ip, NULL);
        ++cycle;
        example_platform_heartbeat(cycle);
        if ((cycle % 150u) == 0u)
        {
            EXAMPLE_LOG_INFO(TAG, "http stats: get=%lu api_hits=%lu tx_bytes=%lu",
                             g_http_server.nx_web_http_server_get_requests, g_api_hits,
                             g_http_server.nx_web_http_server_total_bytes_sent);
        }
        (void)tx_thread_sleep(example_ms_to_ticks(20u));
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_http_srv", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
