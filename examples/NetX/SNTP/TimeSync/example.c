/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo SNTP Client 示例：单播时间同步、状态检测、NTP 转 Unix UTC 秒数与回调通知。
 */
#include "nx_example_common.h"
#include "nxd_sntp_client.h"

#define TAG "NX_SNTP"

/* NTP 纪元（1900-01-01）与 Unix UTC 纪元（1970-01-01）之间的固定秒数差。 */
#define NTP_TO_UNIX_EPOCH_OFFSET 2208988800UL

#ifndef SNTP_DEMO_SERVER_IP
#define SNTP_DEMO_SERVER_IP NX_EX_PEER_IP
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
static NX_SNTP_CLIENT g_sntp_client;

typedef struct
{
    NX_SNTP_TIME time;
    ULONG tick;
    ULONG updates;
} SNTP_SAMPLE;

static volatile SNTP_SAMPLE g_sample;

/** @brief 闰秒通知回调（可选）。 */
static UINT sntp_leap_second_cb(NX_SNTP_CLIENT *client_ptr, UINT indicator)
{
    EXAMPLE_UNUSED(client_ptr);
    EXAMPLE_LOG_INFO(TAG, "leap second indicator=%u", indicator);
    return NX_SUCCESS;
}

/** @brief Kiss-of-Death（服务端限流/拒服）通知回调。 */
static UINT sntp_kod_cb(NX_SNTP_CLIENT *client_ptr, UINT code)
{
    EXAMPLE_UNUSED(client_ptr);
    EXAMPLE_LOG_WARN(TAG, "SNTP Kiss-of-Death code=0x%x", code);
    return NX_SUCCESS;
}

/** @brief 在 SNTP 线程中保存本次校准值与对应节拍，不保留回调参数指针。 */
static VOID sntp_time_update_cb(NX_SNTP_TIME_MESSAGE *time_update_ptr, NX_SNTP_TIME *local_time)
{
    EXAMPLE_UNUSED(time_update_ptr);
    if (local_time != NX_NULL)
    {
        /* 同一核上的读取线程必须看到同次校准的秒、小数及节拍。 */
        TX_INTERRUPT_SAVE_AREA
        TX_DISABLE
        g_sample.time = *local_time;
        g_sample.tick = tx_time_get();
        ++g_sample.updates;
        TX_RESTORE
    }
}

/** @brief 在应用线程中按最近一次校准后的节拍差推算当前 UTC，仅在同步有效时输出。 */
static void log_local_time(void)
{
    UINT synced = NX_FALSE;
    EXAMPLE_CHECK(nx_sntp_client_receiving_updates(&g_sntp_client, &synced));
    if (synced == NX_FALSE)
    {
        EXAMPLE_LOG_INFO(TAG, "synced=0 waiting for SNTP sync");
        return;
    }

    /* 只在复制快照和读节拍时屏蔽中断，换算与日志均在恢复原中断状态后执行。 */
    TX_INTERRUPT_SAVE_AREA
    TX_DISABLE
    SNTP_SAMPLE sample = g_sample;
    ULONG now = tx_time_get();
    TX_RESTORE

    /* NetX Duo 的本地时间只在校准时更新。按无符号差值跨越节拍回绕，
       每次都从同一校准点计算，避免逐次舍入带来的累计误差。 */
    ULONG elapsed = example_ticks_elapsed(sample.tick, now);
    ULONG usec = 0u;
    EXAMPLE_CHECK(nx_sntp_client_utility_fraction_to_usecs(sample.time.fraction, &usec));
    ULONG sub_ticks = elapsed % TX_TIMER_TICKS_PER_SECOND;
    usec += (ULONG)(((ULONG64)sub_ticks * 1000000ULL) / TX_TIMER_TICKS_PER_SECOND);
    ULONG unix_utc = sample.time.seconds - NTP_TO_UNIX_EPOCH_OFFSET +
                     elapsed / TX_TIMER_TICKS_PER_SECOND + usec / 1000000UL;
    EXAMPLE_LOG_INFO(TAG, "synced=%u updates=%lu unix_utc=%lu.%06lu", synced, sample.updates,
                     unix_utc, usec % 1000000UL);
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char srv_str[20];

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "sntp_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "sntp_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_ip_gateway_address_set(&g_ip, NX_EX_GATEWAY_IP));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_udp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    /* 1. 创建 SNTP Client 并注册时间更新回调。 */
    EXAMPLE_CHECK(nx_sntp_client_create(&g_sntp_client, &g_ip, 0u, &g_pool, sntp_leap_second_cb,
                                        sntp_kod_cb, NX_NULL));
    EXAMPLE_CHECK(nx_sntp_client_set_time_update_notify(&g_sntp_client, sntp_time_update_cb));

    /* 2. 配置单播 NTP 服务器地址并启动 SNTP 客户端任务。 */
    EXAMPLE_CHECK(nx_sntp_client_initialize_unicast(&g_sntp_client, SNTP_DEMO_SERVER_IP));
    EXAMPLE_CHECK(nx_sntp_client_set_local_time(&g_sntp_client, NTP_TO_UNIX_EPOCH_OFFSET, 0u));
    EXAMPLE_CHECK(nx_sntp_client_run_unicast(&g_sntp_client));

    nx_example_format_ipv4(SNTP_DEMO_SERVER_IP, srv_str, sizeof(srv_str));
    EXAMPLE_LOG_INFO(TAG, "SNTP unicast client started -> server %s:123", srv_str);

    ULONG cycle = 0u;
    for (;;)
    {
        (void)nx_example_link_poll(&g_ip, NULL);
        ++cycle;
        example_platform_heartbeat(cycle);

        if ((cycle % 100u) == 0u)
        {
            log_local_time();
        }
        (void)tx_thread_sleep(example_ms_to_ticks(20u));
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_sntp", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
