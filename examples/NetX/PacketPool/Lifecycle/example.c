/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo Packet Pool
 * 完整生命周期示例：创建、申请、链式追加、提取、拷贝、耗尽检测与归还校验。
 */
#include "nx_example_common.h"

#define TAG "NX_POOL"

/* 刻意选择较小的单包负载（128 字节），以便在单次 200 字节追加中清晰观察多包链式拼接。 */
#define DEMO_POOL_PAYLOAD 128u
#define DEMO_POOL_COUNT 6u
#define DEMO_POOL_BYTES (DEMO_POOL_COUNT * (sizeof(NX_PACKET) + DEMO_POOL_PAYLOAD))

static TX_THREAD g_app_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_app_stack[NX_EX_APP_STACK_SIZE];

static NX_PACKET_POOL g_demo_pool;
static EXAMPLE_STACK_ALIGN NX_EXAMPLE_DMA UCHAR g_demo_pool_mem[DEMO_POOL_BYTES];

/** @brief 查询包池总包数、可用包数与空池申请次数。 */
static void log_pool_state(const char *stage, ULONG *out_total, ULONG *out_free)
{
    ULONG total = 0u;
    ULONG free_pkts = 0u;
    ULONG empty_req = 0u;
    ULONG empty_susp = 0u;
    ULONG invalid_rel = 0u;

    EXAMPLE_CHECK(nx_packet_pool_info_get(&g_demo_pool, &total, &free_pkts, &empty_req, &empty_susp,
                                          &invalid_rel));
    EXAMPLE_ASSERT(invalid_rel == 0u);
    EXAMPLE_LOG_INFO(TAG, "[%s] total=%lu free=%lu empty_req=%lu", stage, total, free_pkts,
                     empty_req);
    if (out_total != NULL)
    {
        *out_total = total;
    }
    if (out_free != NULL)
    {
        *out_free = free_pkts;
    }
}

/** @brief 演示数据包申请、跨包追加、偏移提取、整链拷贝与无泄漏释放。 */
static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(nx_packet_pool_create(&g_demo_pool, "demo_pool", DEMO_POOL_PAYLOAD,
                                        g_demo_pool_mem, sizeof(g_demo_pool_mem)));

    ULONG total = 0u;
    ULONG free_now = 0u;
    log_pool_state("init", &total, &free_now);
    EXAMPLE_ASSERT(total >= 4u && free_now == total);

    /* 准备 180 字节测试模式，超过单个 128 字节负载，强制触发 2 包链表拼接。 */
    static UCHAR tx_buf[180];
    static UCHAR rx_buf[180];
    for (size_t i = 0u; i < sizeof(tx_buf); ++i)
    {
        tx_buf[i] = (UCHAR)((i * 7u + 3u) & 0xFFu);
    }

    NX_PACKET *pkt = NX_NULL;
    EXAMPLE_CHECK(nx_packet_allocate(&g_demo_pool, &pkt, NX_UDP_PACKET, example_ms_to_ticks(200u)));
    log_pool_state("after_alloc", NULL, &free_now);
    EXAMPLE_ASSERT(free_now == total - 1u);

    /* 分两段追加：60 + 120 = 180 字节，NetX 自动从包池再申请一个续包并挂入 nx_packet_next。 */
    UINT status = nx_packet_data_append(pkt, tx_buf, 60u, &g_demo_pool, example_ms_to_ticks(200u));
    if (status == NX_SUCCESS)
    {
        status =
            nx_packet_data_append(pkt, tx_buf + 60u, 120u, &g_demo_pool, example_ms_to_ticks(200u));
    }
    if (status != NX_SUCCESS)
    {
        (void)nx_packet_release(pkt);
        EXAMPLE_CHECK(status);
    }

    ULONG pkt_len = 0u;
    EXAMPLE_CHECK(nx_packet_length_get(pkt, &pkt_len));
    EXAMPLE_ASSERT(pkt_len == sizeof(tx_buf));
    EXAMPLE_ASSERT(pkt->nx_packet_next != NX_NULL);
    log_pool_state("after_chained_append", NULL, &free_now);
    EXAMPLE_ASSERT(free_now < total - 1u);

    /* 整包提取校验。 */
    ULONG copied = 0u;
    EXAMPLE_CHECK(nx_packet_data_retrieve(pkt, rx_buf, &copied));
    EXAMPLE_ASSERT(copied == sizeof(tx_buf));
    EXAMPLE_ASSERT(memcmp(tx_buf, rx_buf, sizeof(tx_buf)) == 0);

    /* 按偏移提取跨包边界的 32 字节片段，验证链式读取无错位。 */
    UCHAR slice[32];
    ULONG slice_len = 0u;
    EXAMPLE_CHECK(nx_packet_data_extract_offset(pkt, 80u, slice, sizeof(slice), &slice_len));
    EXAMPLE_ASSERT(slice_len == sizeof(slice));
    EXAMPLE_ASSERT(memcmp(tx_buf + 80u, slice, sizeof(slice)) == 0);

    /* 链式拷贝到新包，再验证新包数据与原包一致。 */
    NX_PACKET *copy_pkt = NX_NULL;
    status = nx_packet_copy(pkt, &copy_pkt, &g_demo_pool, example_ms_to_ticks(200u));
    if (status != NX_SUCCESS)
    {
        (void)nx_packet_release(pkt);
        EXAMPLE_CHECK(status);
    }
    log_pool_state("after_copy", NULL, &free_now);

    memset(rx_buf, 0, sizeof(rx_buf));
    EXAMPLE_CHECK(nx_packet_data_retrieve(copy_pkt, rx_buf, &copied));
    EXAMPLE_ASSERT(copied == sizeof(tx_buf));
    EXAMPLE_ASSERT(memcmp(tx_buf, rx_buf, sizeof(tx_buf)) == 0);

    /* 释放原包链与拷贝包链，确认所有包（含链式续包）全部归还无泄漏。 */
    EXAMPLE_CHECK(nx_packet_release(copy_pkt));
    EXAMPLE_CHECK(nx_packet_release(pkt));
    log_pool_state("after_release", NULL, &free_now);
    EXAMPLE_ASSERT(free_now == total);

    /* 演示包池耗尽保护：占满全部包后再非阻塞申请应返回 NX_NO_PACKET，随后全部归还。 */
    NX_PACKET *held[DEMO_POOL_COUNT];
    ULONG held_count = 0u;
    while (held_count < DEMO_POOL_COUNT)
    {
        NX_PACKET *p = NX_NULL;
        UINT rc = nx_packet_allocate(&g_demo_pool, &p, NX_UDP_PACKET, NX_NO_WAIT);
        if (rc != NX_SUCCESS)
        {
            break;
        }
        held[held_count++] = p;
    }
    NX_PACKET *overflow_pkt = NX_NULL;
    EXAMPLE_CHECK_STATUS(nx_packet_allocate(&g_demo_pool, &overflow_pkt, NX_UDP_PACKET, NX_NO_WAIT),
                         NX_NO_PACKET);
    log_pool_state("exhausted", NULL, &free_now);
    EXAMPLE_ASSERT(free_now == 0u);

    for (ULONG i = 0u; i < held_count; ++i)
    {
        EXAMPLE_CHECK(nx_packet_release(held[i]));
    }
    log_pool_state("restored", NULL, &free_now);
    EXAMPLE_ASSERT(free_now == total);
    EXAMPLE_LOG_INFO(TAG, "packet pool lifecycle verification PASSED");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        (void)tx_thread_sleep(example_ms_to_ticks(1000u));
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_pool", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
