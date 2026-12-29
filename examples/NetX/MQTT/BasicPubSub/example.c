/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo MQTT Client 基础发布/订阅示例（连接 Broker、订阅主题、定时发布与回调读取）。
 */
#include "nx_example_mqtt.h"

#define TAG "NX_MQTT_PUB"

#define MQTT_CLIENT_ID "wch-netx-basic"
#define MQTT_TOPIC_PUB "wch/demo/telemetry"
#define MQTT_TOPIC_SUB "wch/demo/cmd"

#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 32)
#define MQTT_THREAD_STACK_SIZE 1536u
#else
#define MQTT_THREAD_STACK_SIZE 3072u
#endif

#define MQTT_EVT_MESSAGE 0x01UL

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

/** @brief 收到订阅消息时的异步通知回调：仅置位事件标志，由应用线程读取消息队列。 */
static VOID mqtt_receive_notify(NXD_MQTT_CLIENT *client_ptr, UINT number_of_messages)
{
    EXAMPLE_UNUSED(client_ptr);
    EXAMPLE_UNUSED(number_of_messages);
    (void)tx_event_flags_set(&g_mqtt_events, MQTT_EVT_MESSAGE, TX_OR);
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char broker_str[20];

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "mqtt_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "mqtt_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    /* 1. 创建 MQTT Client 实例并注册消息到达回调。 */
    EXAMPLE_CHECK(nxd_mqtt_client_create(
        &g_mqtt, "wch_mqtt", MQTT_CLIENT_ID, (UINT)(sizeof(MQTT_CLIENT_ID) - 1u), &g_ip, &g_pool,
        g_mqtt_stack, sizeof(g_mqtt_stack), NX_EX_WORKER_PRIO, NX_NULL, 0u));
    EXAMPLE_CHECK(nxd_mqtt_client_receive_notify_set(&g_mqtt, mqtt_receive_notify));
    mqtt_ack_init(&g_mqtt, MQTT_CONTROL_PACKET_TYPE_SUBACK);

    NXD_ADDRESS broker_ip;
    broker_ip.nxd_ip_version = NX_IP_VERSION_V4;
    broker_ip.nxd_ip_address.v4 = NX_EX_PEER_IP;
    nx_example_format_ipv4(NX_EX_PEER_IP, broker_str, sizeof(broker_str));

    ULONG pub_count = 0u;
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);
        if (link_up == NX_FALSE)
        {
            (void)tx_thread_sleep(example_ms_to_ticks(200u));
            continue;
        }

        /* 2. 连接 MQTT Broker（默认 192.168.41.8:1883，Clean Session）。 */
        EXAMPLE_LOG_INFO(TAG, "connecting to MQTT broker %s:%u...", broker_str, NXD_MQTT_PORT);
        UINT rc = nxd_mqtt_client_connect(&g_mqtt, &broker_ip, NXD_MQTT_PORT, 30u, NX_TRUE,
                                          example_ms_to_ticks(3000u));
        if (rc != NXD_MQTT_SUCCESS)
        {
            EXAMPLE_LOG_WARN(TAG, "connect failed (0x%x), retry in 3s", rc);
            example_platform_heartbeat(pub_count);
            for (UINT i = 0u; i < 150u; ++i)
            {
                (void)nx_example_link_poll(&g_ip, NULL);
                (void)tx_thread_sleep(example_ms_to_ticks(20u));
            }
            continue;
        }

        /* 3. 订阅下行指令主题（同时也可订阅自身发布主题验证闭环）。 */
        USHORT id = mqtt_ack_prepare(&g_mqtt);
        rc = nxd_mqtt_client_subscribe(&g_mqtt, MQTT_TOPIC_SUB, (UINT)(sizeof(MQTT_TOPIC_SUB) - 1u),
                                       0u);
        if (rc == NXD_MQTT_SUCCESS)
        {
            EXAMPLE_LOG_INFO(TAG, "SUBSCRIBE sent %s id=%u", MQTT_TOPIC_SUB, (UINT)id);
            rc = mqtt_ack_wait(TAG, id);
        }
        else
        {
            EXAMPLE_LOG_WARN(TAG, "subscribe failed (rc=0x%x)", rc);
        }

        /* 4. 周期发布 QoS 0 遥测消息并响应下行回调。 */
        while (rc == NXD_MQTT_SUCCESS)
        {
            (void)nx_example_link_poll(&g_ip, &link_up);
            if (link_up == NX_FALSE)
            {
                break;
            }

            static CHAR payload[] = "{\"device\":\"wch\",\"status\":\"ok\"}";
            rc = nxd_mqtt_client_publish(
                &g_mqtt, MQTT_TOPIC_PUB, (UINT)(sizeof(MQTT_TOPIC_PUB) - 1u), payload,
                (UINT)(sizeof(payload) - 1u), NX_FALSE, 0u, example_ms_to_ticks(2000u));
            if (rc != NXD_MQTT_SUCCESS)
            {
                EXAMPLE_LOG_WARN(TAG, "publish failed (0x%x)", rc);
                break;
            }
            ++pub_count;
            EXAMPLE_LOG_INFO(TAG, "published #%lu -> %s", pub_count, MQTT_TOPIC_PUB);
            example_platform_heartbeat(pub_count);

            /* 间隔 2 秒等待下行消息事件并持续轮询链路。 */
            ULONG wait_start = tx_time_get();
            while (!example_timeout_expired(wait_start, tx_time_get(), example_ms_to_ticks(2000u)))
            {
                ULONG flags = 0u;
                if (tx_event_flags_get(&g_mqtt_events, MQTT_EVT_MESSAGE, TX_OR_CLEAR, &flags,
                                       example_ms_to_ticks(50u)) == TX_SUCCESS)
                {
                    mqtt_drain_messages(&g_mqtt, TAG);
                }
                (void)nx_example_link_poll(&g_ip, NULL);
            }
        }

        (void)nxd_mqtt_client_disconnect(&g_mqtt);
        (void)tx_thread_sleep(example_ms_to_ticks(1000u));
    }
}

UINT example_init(void)
{
    nx_system_initialize();
    EXAMPLE_CHECK(tx_event_flags_create(&g_mqtt_events, "mqtt_evts"));

    return tx_thread_create(&g_app_thread, "nx_mqtt_pub", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
