/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo 链路状态变化回调、断线感知与重连恢复示例。
 */
#include "nx_example_common.h"

#define TAG "NX_LINK"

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

static TX_EVENT_FLAGS_GROUP g_link_events;
#define LINK_EVT_CHANGED 0x01UL

static volatile ULONG g_cb_link_state = NX_FALSE;
static volatile ULONG g_cb_count = 0u;

/** @brief 链路变化回调：由 IP 线程上下文触发，仅更新状态并置位事件标志，严禁阻塞。 */
static VOID link_status_change_cb(NX_IP *ip_ptr, UINT interface_index, UINT link_up)
{
    EXAMPLE_UNUSED(ip_ptr);
    EXAMPLE_UNUSED(interface_index);
    g_cb_link_state = link_up ? NX_TRUE : NX_FALSE;
    ++g_cb_count;
    (void)tx_event_flags_set(&g_link_events, LINK_EVT_CHANGED, TX_OR);
}

/** @brief 演示链路状态查询、回调通知以及链路从断开恢复后的免费 ARP 宣告。 */
static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "link_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "link_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));

    /* 注册链路通断通知回调，避免在主逻辑中丢失瞬间链路抖动。 */
    EXAMPLE_CHECK(nx_ip_link_status_change_notify_set(&g_ip, link_status_change_cb));

    /* 使用 nx_ip_status_check() 检查 IP 实例已完成初始化且地址已解析。 */
    ULONG status_flags = 0u;
    UINT check_rc = nx_ip_status_check(&g_ip, NX_IP_INITIALIZE_DONE | NX_IP_ADDRESS_RESOLVED,
                                       &status_flags, example_ms_to_ticks(2000u));
    EXAMPLE_LOG_INFO(TAG, "driver=%s init check=%s flags=0x%lx", NX_EXAMPLE_DRIVER_NAME,
                     nx_example_status_str(check_rc), status_flags);

    ULONG prev_link = NX_FALSE;
    ULONG up_transitions = 0u;
    ULONG down_transitions = 0u;
    ULONG cycle = 0u;

    for (;;)
    {
        ULONG cur_link = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &cur_link);

        /* 同时通过官方 nx_ip_status_check 核对接口链路标志。 */
        ULONG actual = 0u;
        (void)nx_ip_status_check(&g_ip, NX_IP_LINK_ENABLED, &actual, NX_NO_WAIT);
        ULONG link_enabled = (actual & NX_IP_LINK_ENABLED) ? NX_TRUE : NX_FALSE;
        ULONG effective_link =
            (cur_link != NX_FALSE && link_enabled != NX_FALSE) ? NX_TRUE : NX_FALSE;

        ULONG flags = 0u;
        if (tx_event_flags_get(&g_link_events, LINK_EVT_CHANGED, TX_OR_CLEAR, &flags, TX_NO_WAIT) ==
            TX_SUCCESS)
        {
            EXAMPLE_LOG_INFO(TAG, "callback notified: link=%lu cb_count=%lu", g_cb_link_state,
                             g_cb_count);
        }

        if (effective_link != prev_link)
        {
            prev_link = effective_link;
            if (effective_link != NX_FALSE)
            {
                ++up_transitions;
                /* 链路恢复时清理陈旧动态 ARP 并发送免费 ARP，促使交换机与对端刷新 MAC 映射。 */
                (void)nx_arp_dynamic_entries_invalidate(&g_ip);
                UINT garp_rc = nx_arp_gratuitous_send(&g_ip, NX_NULL);
                EXAMPLE_LOG_INFO(TAG, "link UP (#%lu), gratuitous ARP=%s", up_transitions,
                                 nx_example_status_str(garp_rc));
            }
            else
            {
                ++down_transitions;
                EXAMPLE_LOG_WARN(TAG, "link DOWN (#%lu), waiting for recovery...",
                                 down_transitions);
            }
        }

        ++cycle;
        example_platform_heartbeat(cycle);
        if ((cycle % 200u) == 0u)
        {
            EXAMPLE_LOG_INFO(TAG, "steady link=%lu up=%lu down=%lu", effective_link, up_transitions,
                             down_transitions);
        }
        (void)tx_thread_sleep(example_ms_to_ticks(10u));
    }
}

UINT example_init(void)
{
    nx_system_initialize();
    EXAMPLE_CHECK(tx_event_flags_create(&g_link_events, "link_evts"));

    return tx_thread_create(&g_app_thread, "nx_link", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
