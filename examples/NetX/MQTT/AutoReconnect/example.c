/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo MQTT 心跳保活、断线通知回调与指数退避自动重连重订示例。
 */
#include "nx_example_mqtt.h"

#define TAG "NX_MQTT_RECON"

#define MQTT_CLIENT_ID "wch-netx-recon"
#define MQTT_SUB_TOPIC "wch/recon/cmd"
#define MQTT_PUB_TOPIC "wch/recon/hb"
#define MQTT_KEEPALIVE_SEC 15u
#define BACKOFF_INIT_MS 1000u
#define BACKOFF_MAX_MS 16000u

#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 32)
#define MQTT_THREAD_STACK_SIZE 1536u
#else
#define MQTT_THREAD_STACK_SIZE 3072u
#endif

#define EVT_DISCONNECTED 0x01UL
#define EVT_RX_MESSAGE 0x02UL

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

static NXD_MQTT_CLIENT g_mqtt;
static EXAMPLE_STACK_ALIGN UCHAR g_mqtt_stack[MQTT_THREAD_STACK_SIZE];
static TX_EVENT_FLAGS_GROUP g_mqtt_events;

/** @brief Broker 断开或 Keepalive PINGRESP 超时时由 MQTT 内部线程触发。 */
static VOID on_mqtt_disconnect(NXD_MQTT_CLIENT *client_ptr)
{
    EXAMPLE_UNUSED(client_ptr);
    (void)tx_event_flags_set(&g_mqtt_events, EVT_DISCONNECTED, TX_OR);
}

/** @brief 收到订阅消息时通知应用线程及时消费。 */
static VOID on_mqtt_message(NXD_MQTT_CLIENT *client_ptr, UINT count)
{
    EXAMPLE_UNUSED(client_ptr);
    EXAMPLE_UNUSED(count);
    (void)tx_event_flags_set(&g_mqtt_events, EVT_RX_MESSAGE, TX_OR);
}

/** @brief 退避休眠期间持续调用链路轮询，确保网线插拔立即可感知。 */
static void wait_with_poll(ULONG ms)
{
    ULONG start = tx_time_get();
    ULONG ticks = example_ms_to_ticks(ms);
    while (!example_timeout_expired(start, tx_time_get(), ticks))
    {
        (void)nx_example_link_poll(&g_ip, NULL);
        (void)tx_thread_sleep(example_ms_to_ticks(20u));
    }
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char broker_str[20];

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "mqtt_rc_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "mqtt_rc_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    EXAMPLE_CHECK(nxd_mqtt_client_create(
        &g_mqtt, "wch_mqtt_rc", MQTT_CLIENT_ID, (UINT)(sizeof(MQTT_CLIENT_ID) - 1u), &g_ip, &g_pool,
        g_mqtt_stack, sizeof(g_mqtt_stack), NX_EX_WORKER_PRIO, NX_NULL, 0u));
    EXAMPLE_CHECK(nxd_mqtt_client_disconnect_notify_set(&g_mqtt, on_mqtt_disconnect));
    EXAMPLE_CHECK(nxd_mqtt_client_receive_notify_set(&g_mqtt, on_mqtt_message));
    mqtt_ack_init(&g_mqtt, MQTT_CONTROL_PACKET_TYPE_SUBACK);

    NXD_ADDRESS broker_ip;
    broker_ip.nxd_ip_version = NX_IP_VERSION_V4;
    broker_ip.nxd_ip_address.v4 = NX_EX_PEER_IP;
    nx_example_format_ipv4(NX_EX_PEER_IP, broker_str, sizeof(broker_str));

    ULONG backoff_ms = BACKOFF_INIT_MS;
    ULONG reconnect_count = 0u;
    ULONG hb_count = 0u;

    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);
        if (link_up == NX_FALSE)
        {
            wait_with_poll(500u);
            continue;
        }

        /* 清除残留断线事件后发起建连（启用 15 秒 Keepalive 心跳）。 */
        ULONG dummy = 0u;
        (void)tx_event_flags_get(&g_mqtt_events, EVT_DISCONNECTED | EVT_RX_MESSAGE, TX_OR_CLEAR,
                                 &dummy, TX_NO_WAIT);

        ++reconnect_count;
        EXAMPLE_LOG_INFO(TAG, "connect #%lu -> %s:%u (keepalive=%us)", reconnect_count, broker_str,
                         NXD_MQTT_PORT, MQTT_KEEPALIVE_SEC);
        UINT rc = nxd_mqtt_client_connect(&g_mqtt, &broker_ip, NXD_MQTT_PORT, MQTT_KEEPALIVE_SEC,
                                          NX_TRUE, example_ms_to_ticks(3000u));
        if (rc != NXD_MQTT_SUCCESS)
        {
            EXAMPLE_LOG_WARN(TAG, "connect failed=0x%x, backoff=%lums", rc, backoff_ms);
            example_platform_heartbeat(reconnect_count);
            wait_with_poll(backoff_ms);
            backoff_ms = (backoff_ms * 2u <= BACKOFF_MAX_MS) ? (backoff_ms * 2u) : BACKOFF_MAX_MS;
            continue;
        }

        /* Clean Session 每次重连后必须重新订阅所有业务主题。 */
        USHORT id = mqtt_ack_prepare(&g_mqtt);
        rc = nxd_mqtt_client_subscribe(&g_mqtt, MQTT_SUB_TOPIC, (UINT)(sizeof(MQTT_SUB_TOPIC) - 1u),
                                       1u);
        if (rc == NXD_MQTT_SUCCESS)
        {
            EXAMPLE_LOG_INFO(TAG, "session #%lu online, SUBSCRIBE sent %s id=%u", reconnect_count,
                             MQTT_SUB_TOPIC, (UINT)id);
            rc = mqtt_ack_wait(TAG, id);
        }
        if (rc != NXD_MQTT_SUCCESS)
        {
            EXAMPLE_LOG_WARN(TAG, "re-subscribe failed=0x%x", rc);
            (void)nxd_mqtt_client_disconnect(&g_mqtt);
            wait_with_poll(backoff_ms);
            backoff_ms = (backoff_ms * 2u <= BACKOFF_MAX_MS) ? (backoff_ms * 2u) : BACKOFF_MAX_MS;
            continue;
        }
        backoff_ms = BACKOFF_INIT_MS;

        ULONG last_pub_tick = tx_time_get();
        for (;;)
        {
            (void)nx_example_link_poll(&g_ip, &link_up);
            if (link_up == NX_FALSE)
            {
                EXAMPLE_LOG_WARN(TAG, "ETH link lost, triggering MQTT reconnect");
                break;
            }

            ULONG flags = 0u;
            if (tx_event_flags_get(&g_mqtt_events, EVT_DISCONNECTED | EVT_RX_MESSAGE, TX_OR_CLEAR,
                                   &flags, example_ms_to_ticks(50u)) == TX_SUCCESS)
            {
                if ((flags & EVT_DISCONNECTED) != 0u)
                {
                    EXAMPLE_LOG_WARN(TAG, "disconnect callback fired, reconnecting...");
                    break;
                }
                if ((flags & EVT_RX_MESSAGE) != 0u)
                {
                    mqtt_drain_messages(&g_mqtt, TAG);
                }
            }

            if (example_timeout_expired(last_pub_tick, tx_time_get(), example_ms_to_ticks(3000u)))
            {
                last_pub_tick = tx_time_get();
                static CHAR hb[] = "alive";
                UINT pub_rc = nxd_mqtt_client_publish(
                    &g_mqtt, MQTT_PUB_TOPIC, (UINT)(sizeof(MQTT_PUB_TOPIC) - 1u), hb,
                    (UINT)(sizeof(hb) - 1u), NX_FALSE, 1u, example_ms_to_ticks(2000u));
                if (pub_rc != NXD_MQTT_SUCCESS)
                {
                    EXAMPLE_LOG_WARN(TAG, "publish failed=0x%x, reconnecting...", pub_rc);
                    break;
                }
                ++hb_count;
                example_platform_heartbeat(hb_count);
            }
        }

        (void)nxd_mqtt_client_disconnect(&g_mqtt);
        wait_with_poll(backoff_ms);
    }
}

UINT example_init(void)
{
    nx_system_initialize();
    EXAMPLE_CHECK(tx_event_flags_create(&g_mqtt_events, "mqtt_rc_evts"));

    return tx_thread_create(&g_app_thread, "nx_mqtt_rc", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
