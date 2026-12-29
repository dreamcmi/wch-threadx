/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo TFTP Client 示例：通过 UDP 69 端口分块上传并回读校验文件。
 */
#include "nx_example_common.h"
#include "nxd_tftp_client.h"

#define TAG "NX_TFTP_CLI"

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
static NX_TFTP_CLIENT g_tftp_client;

/** @brief 上传一个短数据块并逐字节核对回读内容。 */
static void run_tftp_transfer(ULONG round)
{
    char srv_str[20];
    nx_example_format_ipv4(NX_EX_PEER_IP, srv_str, sizeof(srv_str));

    static CHAR file_data[] = "WCH ThreadX NetX Duo TFTP Client transfer payload.\r\n";
    const ULONG data_len = (ULONG)(sizeof(file_data) - 1u);

    /* 1. TFTP 写入（WRQ）：打开远端文件 -> 分配专用 TFTP 包 -> 追加并发送 -> 关闭。 */
    UINT rc = nx_tftp_client_file_open(&g_tftp_client, "tftp_demo.txt", NX_EX_PEER_IP,
                                       NX_TFTP_OPEN_FOR_WRITE, example_ms_to_ticks(2000u));
    if (rc != NX_SUCCESS)
    {
        EXAMPLE_LOG_WARN(TAG, "round=%lu WRQ %s:69 failed (0x%x)", round, srv_str, rc);
        return;
    }

    NX_PACKET *tx_pkt = NX_NULL;
    rc = nx_tftp_client_packet_allocate(&g_pool, &tx_pkt, example_ms_to_ticks(1000u));
    if (rc == NX_SUCCESS)
    {
        rc =
            nx_packet_data_append(tx_pkt, file_data, data_len, &g_pool, example_ms_to_ticks(1000u));
        if (rc != NX_SUCCESS)
        {
            EXAMPLE_CHECK(nx_packet_release(tx_pkt));
        }
        else
        {
            /* 注意：nx_tftp_client_file_write() 在状态检查通过后即接管 tx_pkt：
               UDP 发送失败会在内部自动释放该包，发送成功但等待 ACK 超时（NX_TFTP_TIMEOUT）
               时该包也已交由协议栈释放；仅在未打开/参数非法提前返回时才需调用者释放。 */
            rc = nx_tftp_client_file_write(&g_tftp_client, tx_pkt, example_ms_to_ticks(2000u));
            if (rc == NX_TFTP_NOT_OPEN || rc == NX_PTR_ERROR)
            {
                EXAMPLE_CHECK(nx_packet_release(tx_pkt));
            }
        }
    }
    UINT close_rc = nx_tftp_client_file_close(&g_tftp_client);
    if (rc != NX_SUCCESS || close_rc != NX_SUCCESS)
    {
        EXAMPLE_LOG_WARN(TAG, "round=%lu TFTP write failed (write=0x%x close=0x%x)", round, rc,
                         close_rc);
        return;
    }
    EXAMPLE_LOG_INFO(TAG, "round=%lu TFTP write tftp_demo.txt (%lu B) status=0x%x", round, data_len,
                     rc);

    /* 2. TFTP 读取（RRQ）：循环接收每个 <=512 字节数据块直到 NX_TFTP_END_OF_FILE。 */
    rc = nx_tftp_client_file_open(&g_tftp_client, "tftp_demo.txt", NX_EX_PEER_IP,
                                  NX_TFTP_OPEN_FOR_READ, example_ms_to_ticks(2000u));
    if (rc != NX_SUCCESS)
    {
        EXAMPLE_LOG_WARN(TAG, "round=%lu RRQ failed (0x%x)", round, rc);
        return;
    }

    UCHAR received[sizeof(file_data) - 1u];
    ULONG total_read = 0u;
    for (;;)
    {
        NX_PACKET *rx_pkt = NX_NULL;
        rc = nx_tftp_client_file_read(&g_tftp_client, &rx_pkt, example_ms_to_ticks(2000u));
        if (rx_pkt != NX_NULL)
        {
            ULONG len = rx_pkt->nx_packet_length;
            ULONG copied = 0u;
            if (len > data_len - total_read)
            {
                rc = NX_SIZE_ERROR;
            }
            else if (len != 0u && (nx_packet_data_extract_offset(rx_pkt, 0u, received + total_read,
                                                                 len, &copied) != NX_SUCCESS ||
                                   copied != len))
            {
                rc = NX_NOT_SUCCESSFUL;
            }
            total_read += copied;
            EXAMPLE_CHECK(nx_packet_release(rx_pkt));
        }
        if (rc == NX_TFTP_END_OF_FILE)
        {
            break;
        }
        if (rc != NX_SUCCESS)
        {
            UINT err_code = 0u;
            CHAR *err_str = NX_NULL;
            (void)nx_tftp_client_error_info_get(&g_tftp_client, &err_code, &err_str);
            EXAMPLE_LOG_WARN(TAG, "round=%lu TFTP read err=0x%x code=%u msg=%s", round, rc,
                             err_code, err_str ? err_str : "(none)");
            break;
        }
    }
    close_rc = nx_tftp_client_file_close(&g_tftp_client);
    if (rc != NX_TFTP_END_OF_FILE || close_rc != NX_SUCCESS || total_read != data_len ||
        memcmp(received, file_data, data_len) != 0)
    {
        EXAMPLE_LOG_WARN(TAG, "round=%lu TFTP verify failed (%lu B, read=0x%x close=0x%x)", round,
                         total_read, rc, close_rc);
        return;
    }
    EXAMPLE_LOG_INFO(TAG, "round=%lu TFTP read complete (%lu B, verified)", round, total_read);
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "tftp_cli_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "tftp_cli_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_udp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    EXAMPLE_CHECK(nx_tftp_client_create(&g_tftp_client, "wch_tftp_cli", &g_ip, &g_pool));

    ULONG round = 0u;
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);
        if (link_up != NX_FALSE)
        {
            ++round;
            run_tftp_transfer(round);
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

    return tx_thread_create(&g_app_thread, "nx_tftp_cli", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
