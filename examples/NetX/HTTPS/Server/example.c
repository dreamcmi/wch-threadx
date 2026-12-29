/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo HTTPS Server 示例：配置 X.509 服务端证书、P-256 套件与 FileX RAM Disk
 * 提供加密网页服务。
 */
#include "nx_example_common.h"
#include "nx_example_certs.h"
#include "fx_api.h"
#include "nx_web_http_server.h"
#include "nx_secure_tls_api.h"

#define TAG "NX_HTTPS_SRV"

extern VOID _fx_ram_driver(FX_MEDIA *media_ptr);

#define HTTPS_SRV_STACK_SIZE 4096u
#define RAM_DISK_SECTORS 48u
#define RAM_DISK_SECTOR_SIZE 256u
#define RAM_MEDIA_BUF_SIZE 1024u

/* nx_tcpserver_tls_setup() 会按 NX_WEB_HTTP_SERVER_SESSION_MAX（默认 2）等分元数据与包缓冲。 */
#define HTTPS_TLS_METADATA_SIZE (NX_WEB_HTTP_SERVER_SESSION_MAX * 8192u)
#define HTTPS_TLS_PKT_BUF_SIZE (NX_WEB_HTTP_SERVER_SESSION_MAX * 4096u)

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

static NX_WEB_HTTP_SERVER g_https_server;
static EXAMPLE_STACK_ALIGN UCHAR g_https_srv_stack[HTTPS_SRV_STACK_SIZE];

static NX_SECURE_X509_CERT g_server_cert;
static _Alignas(16) UCHAR g_tls_metadata[HTTPS_TLS_METADATA_SIZE];
static _Alignas(16) UCHAR g_tls_pkt_buf[HTTPS_TLS_PKT_BUF_SIZE];

static volatile ULONG g_secure_api_hits = 0u;

/** @brief 初始化静态 FileX RAM Disk 并写入 HTTPS 演示首页。 */
static void setup_ram_disk(void)
{
    fx_system_initialize();
    EXAMPLE_CHECK(fx_media_format(&g_ram_disk, _fx_ram_driver, g_ram_disk_mem, g_media_cache,
                                  sizeof(g_media_cache), "WCH_TLS", 1u, 16u, 0u, RAM_DISK_SECTORS,
                                  RAM_DISK_SECTOR_SIZE, 1u, 1u, 1u));
    EXAMPLE_CHECK(fx_media_open(&g_ram_disk, "ram_tls", _fx_ram_driver, g_ram_disk_mem,
                                g_media_cache, sizeof(g_media_cache)));

    static const CHAR html[] =
        "<!doctype html><html><body><h1>WCH NetX HTTPS Server (TLS 1.2 P-256)</h1></body></html>\n";
    FX_FILE file;
    EXAMPLE_CHECK(fx_file_create(&g_ram_disk, "index.html"));
    EXAMPLE_CHECK(fx_file_open(&g_ram_disk, &file, "index.html", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&file, (VOID *)(uintptr_t)html, (ULONG)(sizeof(html) - 1u)));
    EXAMPLE_CHECK(fx_file_close(&file));
}

/** @brief HTTPS 请求回调：为 /api/info 返回 JSON，其余请求回退到 FileX RAM Disk。 */
static UINT https_request_notify(NX_WEB_HTTP_SERVER *server_ptr, UINT request_type, CHAR *resource,
                                 NX_PACKET *packet_ptr)
{
    EXAMPLE_UNUSED(packet_ptr);

    if (request_type == NX_WEB_HTTP_SERVER_GET_REQUEST && strcmp(resource, "/api/info") == 0)
    {
        ++g_secure_api_hits;
        static const CHAR body[] = "{\"tls\":\"1.2\",\"curve\":\"P-256\",\"status\":\"ok\"}\n";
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
        EXAMPLE_LOG_INFO(TAG, "served HTTPS /api/info (#%lu)", g_secure_api_hits);
        return NX_WEB_HTTP_CALLBACK_COMPLETED;
    }
    return NX_SUCCESS;
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char ip_str[20];

    nx_secure_tls_initialize();
    setup_ram_disk();

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "https_srv_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "https_srv_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    /* 1. 装载本地测试 X.509 服务端证书与配套 P-256 EC 私钥（仅限本地测试）。 */
    EXAMPLE_CHECK(nx_secure_x509_certificate_initialize(
        &g_server_cert, (UCHAR *)(uintptr_t)nx_example_server_cert_der,
        (USHORT)sizeof(nx_example_server_cert_der), NX_NULL, 0u, nx_example_server_key_der,
        (USHORT)sizeof(nx_example_server_key_der), NX_SECURE_X509_KEY_TYPE_EC_DER));

    /* 2. 创建 HTTPS 服务端并绑定 TLS 会话缓冲与 P-256 椭圆曲线表。 */
    EXAMPLE_CHECK(nx_web_http_server_create(
        &g_https_server, "wch_https_srv", &g_ip, NX_WEB_HTTPS_SERVER_PORT, &g_ram_disk,
        g_https_srv_stack, sizeof(g_https_srv_stack), &g_pool, NX_NULL, https_request_notify));
    EXAMPLE_CHECK(nx_web_http_server_secure_configure(
        &g_https_server, &nx_example_tls_crypto, g_tls_metadata, sizeof(g_tls_metadata),
        g_tls_pkt_buf, sizeof(g_tls_pkt_buf), &g_server_cert, NX_NULL, 0u, NX_NULL, 0u, NX_NULL,
        0u));
    EXAMPLE_CHECK(nx_web_http_server_secure_ecc_configure(&g_https_server, nx_example_ecc_groups,
                                                          1u, nx_example_ecc_curves));

    /* 3. 启动 HTTPS 443 端口监听。 */
    EXAMPLE_CHECK(nx_web_http_server_start(&g_https_server));

    nx_example_format_ipv4(NX_EX_LOCAL_IP, ip_str, sizeof(ip_str));
    EXAMPLE_LOG_INFO(TAG, "HTTPS server listening at https://%s:%u/", ip_str,
                     NX_WEB_HTTPS_SERVER_PORT);

    ULONG cycle = 0u;
    for (;;)
    {
        (void)nx_example_link_poll(&g_ip, NULL);
        ++cycle;
        example_platform_heartbeat(cycle);
        if ((cycle % 150u) == 0u)
        {
            EXAMPLE_LOG_INFO(TAG, "https stats: get=%lu api_hits=%lu tx=%lu B",
                             g_https_server.nx_web_http_server_get_requests, g_secure_api_hits,
                             g_https_server.nx_web_http_server_total_bytes_sent);
        }
        (void)tx_thread_sleep(example_ms_to_ticks(20u));
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_https_srv", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
