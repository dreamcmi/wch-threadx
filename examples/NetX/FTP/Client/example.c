/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo FTP Client 示例：被动模式连接、列目录、文件上传与文件下载。
 */
#include "nx_example_common.h"
#include "nxd_ftp_client.h"

#define TAG "NX_FTP_CLI"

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
static NX_FTP_CLIENT g_ftp_client;

/** @brief 执行一轮完整的 FTP 登录、列目录、上传 demo.txt、回读 demo.txt 并退出。 */
static void run_ftp_session(ULONG round)
{
    char srv_str[20];
    nx_example_format_ipv4(NX_EX_PEER_IP, srv_str, sizeof(srv_str));

    EXAMPLE_CHECK(
        nx_ftp_client_create(&g_ftp_client, "wch_ftp_cli", &g_ip, NX_EX_TCP_WINDOW, &g_pool));
    /* 使用 PASV 被动模式，便于穿透主机防火墙并与现代 FTP 服务端兼容。 */
    EXAMPLE_CHECK(nx_ftp_client_passive_mode_set(&g_ftp_client, NX_TRUE));

    UINT rc = nx_ftp_client_connect(&g_ftp_client, NX_EX_PEER_IP, "anonymous", "wch@local",
                                    example_ms_to_ticks(3000u));
    if (rc != NX_SUCCESS)
    {
        EXAMPLE_LOG_WARN(TAG, "round=%lu connect %s:21 failed (0x%x)", round, srv_str, rc);
        EXAMPLE_CHECK(nx_ftp_client_delete(&g_ftp_client));
        return;
    }
    EXAMPLE_LOG_INFO(TAG, "round=%lu connected to FTP server %s", round, srv_str);

    /* 1. 获取根目录列表并释放每个列表数据包。 */
    NX_PACKET *list_pkt = NX_NULL;
    ULONG list_bytes = 0u;
    rc = nx_ftp_client_directory_listing_get(&g_ftp_client, "", &list_pkt,
                                             example_ms_to_ticks(2000u));
    for (;;)
    {
        if (list_pkt != NX_NULL)
        {
            list_bytes += list_pkt->nx_packet_length;
            EXAMPLE_CHECK(nx_packet_release(list_pkt));
            list_pkt = NX_NULL;
        }
        if (rc != NX_SUCCESS)
        {
            break;
        }
        rc = nx_ftp_client_directory_listing_continue(&g_ftp_client, &list_pkt,
                                                      example_ms_to_ticks(2000u));
    }
    if (rc != NX_FTP_END_OF_LISTING)
    {
        EXAMPLE_LOG_WARN(TAG, "directory listing failed (%lu B, rc=0x%x)", list_bytes, rc);
        goto disconnect;
    }
    EXAMPLE_LOG_INFO(TAG, "directory listing received (%lu B)", list_bytes);

    /* 2. 上传文件 demo.txt（写失败时必须释放发送包）。 */
    static CHAR upload_text[] = "WCH ThreadX NetX Duo FTP Client upload sample.\r\n";
    rc = nx_ftp_client_file_open(&g_ftp_client, "demo.txt", NX_FTP_OPEN_FOR_WRITE,
                                 example_ms_to_ticks(2000u));
    if (rc != NX_SUCCESS)
    {
        EXAMPLE_LOG_WARN(TAG, "open demo.txt for write failed (rc=0x%x)", rc);
        goto disconnect;
    }
    NX_PACKET *tx_pkt = NX_NULL;
    rc = nx_packet_allocate(&g_pool, &tx_pkt, NX_TCP_PACKET, example_ms_to_ticks(1000u));
    if (rc == NX_SUCCESS)
    {
        rc = nx_packet_data_append(tx_pkt, upload_text, (ULONG)(sizeof(upload_text) - 1u), &g_pool,
                                   example_ms_to_ticks(1000u));
        if (rc == NX_SUCCESS)
        {
            rc = nx_ftp_client_file_write(&g_ftp_client, tx_pkt, example_ms_to_ticks(2000u));
        }
        if (rc != NX_SUCCESS)
        {
            EXAMPLE_CHECK(nx_packet_release(tx_pkt));
        }
    }
    /* close 等待控制连接上的传输结果。写入失败时不得继续回读同名旧文件。 */
    UINT close_rc = nx_ftp_client_file_close(&g_ftp_client, example_ms_to_ticks(2000u));
    if (rc != NX_SUCCESS || close_rc != NX_SUCCESS)
    {
        EXAMPLE_LOG_WARN(TAG, "upload demo.txt failed (write=0x%x close=0x%x)", rc, close_rc);
        goto disconnect;
    }
    EXAMPLE_LOG_INFO(TAG, "upload demo.txt status=0x%x", rc);

    /* 3. 下载回读 demo.txt，验证文件内容并释放所有接收包。 */
    rc = nx_ftp_client_file_open(&g_ftp_client, "demo.txt", NX_FTP_OPEN_FOR_READ,
                                 example_ms_to_ticks(2000u));
    if (rc != NX_SUCCESS)
    {
        EXAMPLE_LOG_WARN(TAG, "open demo.txt for read failed (rc=0x%x)", rc);
        goto disconnect;
    }
    UCHAR received[sizeof(upload_text) - 1u];
    ULONG rx_bytes = 0u;
    do
    {
        NX_PACKET *rx_pkt = NX_NULL;
        rc = nx_ftp_client_file_read(&g_ftp_client, &rx_pkt, example_ms_to_ticks(2000u));
        if (rx_pkt != NX_NULL)
        {
            ULONG len = rx_pkt->nx_packet_length;
            ULONG copied = 0u;
            if (len > sizeof(received) - rx_bytes)
            {
                rc = NX_SIZE_ERROR;
            }
            else if (len != 0u && (nx_packet_data_extract_offset(rx_pkt, 0u, received + rx_bytes,
                                                                 len, &copied) != NX_SUCCESS ||
                                   copied != len))
            {
                rc = NX_NOT_SUCCESSFUL;
            }
            rx_bytes += copied;
            EXAMPLE_CHECK(nx_packet_release(rx_pkt));
        }
    } while (rc == NX_SUCCESS);
    close_rc = nx_ftp_client_file_close(&g_ftp_client, example_ms_to_ticks(2000u));
    if (rc != NX_FTP_END_OF_FILE || close_rc != NX_SUCCESS || rx_bytes != sizeof(received) ||
        memcmp(received, upload_text, sizeof(received)) != 0)
    {
        EXAMPLE_LOG_WARN(TAG, "download demo.txt failed (%lu B, read=0x%x close=0x%x)", rx_bytes,
                         rc, close_rc);
        goto disconnect;
    }
    EXAMPLE_LOG_INFO(TAG, "download demo.txt done (%lu B, verified)", rx_bytes);

disconnect:
    rc = nx_ftp_client_disconnect(&g_ftp_client, example_ms_to_ticks(1000u));
    if (rc != NX_SUCCESS)
    {
        EXAMPLE_LOG_WARN(TAG, "disconnect failed (rc=0x%x)", rc);
    }
    EXAMPLE_CHECK(nx_ftp_client_delete(&g_ftp_client));
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "ftp_cli_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "ftp_cli_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    ULONG round = 0u;
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);
        if (link_up != NX_FALSE)
        {
            ++round;
            run_ftp_session(round);
            example_platform_heartbeat(round);
        }

        for (UINT i = 0u; i < 200u; ++i)
        {
            (void)nx_example_link_poll(&g_ip, NULL);
            (void)tx_thread_sleep(example_ms_to_ticks(20u));
        }
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_ftp_cli", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
