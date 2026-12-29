/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo HTTP Client 流式分块下载示例：边下载边累计字节数并计算增量 FNV-1a 校验和。
 */
#include "nx_example_common.h"
#include "nx_web_http_client.h"

#define TAG "NX_HTTP_DL"

#ifndef HTTP_DL_SERVER_PORT
#define HTTP_DL_SERVER_PORT 80u
#endif
#ifndef HTTP_DL_RESOURCE
#define HTTP_DL_RESOURCE "/firmware.bin"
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

/** @brief 对一段下载字节流更新 32 位 FNV-1a 增量校验值，避免在 MCU 上整文件缓存。 */
static ULONG fnv1a_update(ULONG hash, const UCHAR *data, ULONG len)
{
    for (ULONG i = 0u; i < len; ++i)
    {
        hash ^= (ULONG)data[i];
        hash *= 16777619UL;
    }
    return hash;
}

/** @brief 分块下载指定 HTTP 资源，实时提取链式数据包、累计校验并严格释放包池。 */
static void download_resource(NXD_ADDRESS *server_ip, CHAR *host_str, ULONG round)
{
    EXAMPLE_CHECK(
        nx_web_http_client_create(&g_http_client, "wch_http_dl", &g_ip, &g_pool, NX_EX_TCP_WINDOW));

    ULONG start_tick = tx_time_get();
    UINT rc = nx_web_http_client_get_start(&g_http_client, server_ip, HTTP_DL_SERVER_PORT,
                                           HTTP_DL_RESOURCE, host_str, NX_NULL, NX_NULL,
                                           example_ms_to_ticks(3000u));
    if (rc != NX_SUCCESS)
    {
        EXAMPLE_LOG_WARN(TAG, "round=%lu GET %s failed (0x%x)", round, HTTP_DL_RESOURCE, rc);
        EXAMPLE_CHECK(nx_web_http_client_delete(&g_http_client));
        return;
    }

    ULONG total_bytes = 0u;
    ULONG chunks = 0u;
    ULONG checksum = 2166136261UL; /* FNV-1a 初始偏移基数 */
    UCHAR scratch[128];

    for (;;)
    {
        (void)nx_example_link_poll(&g_ip, NULL);

        NX_PACKET *pkt = NX_NULL;
        rc = nx_web_http_client_response_body_get(&g_http_client, &pkt, example_ms_to_ticks(3000u));
        if (rc != NX_SUCCESS && rc != NX_WEB_HTTP_GET_DONE)
        {
            EXAMPLE_LOG_WARN(TAG, "round=%lu stream interrupted at %lu B (rc=0x%x)", round,
                             total_bytes, rc);
            break;
        }
        if (pkt != NX_NULL)
        {
            ULONG offset = 0u;
            while (offset < pkt->nx_packet_length)
            {
                ULONG copied = 0u;
                ULONG take = pkt->nx_packet_length - offset;
                if (take > sizeof(scratch))
                {
                    take = sizeof(scratch);
                }
                UINT ext = nx_packet_data_extract_offset(pkt, offset, scratch, take, &copied);
                if (ext != NX_SUCCESS || copied != take)
                {
                    EXAMPLE_LOG_WARN(TAG, "round=%lu extract failed at %lu B (rc=0x%x copied=%lu)",
                                     round, total_bytes + offset, ext, copied);
                    break;
                }
                checksum = fnv1a_update(checksum, scratch, copied);
                offset += copied;
            }
            ULONG packet_bytes = pkt->nx_packet_length;
            /* 每片处理完毕立即归还数据包，确保下载任意大小文件均不耗尽包池。 */
            EXAMPLE_CHECK(nx_packet_release(pkt));
            if (offset != packet_bytes)
            {
                break;
            }
            if (offset != 0u)
            {
                total_bytes += offset;
                ++chunks;
            }
        }

        if (rc == NX_WEB_HTTP_GET_DONE)
        {
            if (total_bytes == 0u)
            {
                EXAMPLE_LOG_WARN(TAG, "round=%lu empty resource %s", round, HTTP_DL_RESOURCE);
                break;
            }
            ULONG elapsed_ms =
                example_ticks_to_ms(example_ticks_elapsed(start_tick, tx_time_get()));
            EXAMPLE_LOG_INFO(TAG,
                             "round=%lu downloaded %s: %lu B in %lu chunks (%lums) fnv=0x%08lx",
                             round, HTTP_DL_RESOURCE, total_bytes, chunks, elapsed_ms, checksum);
            break;
        }
    }

    EXAMPLE_CHECK(nx_web_http_client_delete(&g_http_client));
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char host_str[20];

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "http_dl_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "http_dl_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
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
            download_resource(&server_ip, host_str, round);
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

    return tx_thread_create(&g_app_thread, "nx_http_dl", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
