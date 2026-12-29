/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo MQTT QoS0/QoS1 发布、遗嘱消息（LWT）与保留消息（Retain）示例。
 */
#include "nx_example_mqtt.h"

#define TAG "NX_MQTT_QOS"

#define MQTT_CLIENT_ID "wch-netx-qos-lwt"
#define TOPIC_STATUS "wch/device/status"
#define TOPIC_QOS0 "wch/sensor/temp"
#define TOPIC_QOS1 "wch/alarm/event"

#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 32)
#define MQTT_THREAD_STACK_SIZE 1536u
#else
#define MQTT_THREAD_STACK_SIZE 3072u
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

static NXD_MQTT_CLIENT g_mqtt;
static EXAMPLE_STACK_ALIGN UCHAR g_mqtt_stack[MQTT_THREAD_STACK_SIZE];

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char broker_str[20];

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "mqtt_qos_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "mqtt_qos_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    EXAMPLE_CHECK(nxd_mqtt_client_create(
        &g_mqtt, "wch_mqtt_qos", MQTT_CLIENT_ID, (UINT)(sizeof(MQTT_CLIENT_ID) - 1u), &g_ip,
        &g_pool, g_mqtt_stack, sizeof(g_mqtt_stack), NX_EX_WORKER_PRIO, NX_NULL, 0u));
    mqtt_ack_init(&g_mqtt, MQTT_CONTROL_PACKET_TYPE_PUBACK);

    /* NetX Duo 只保存指针，所有连接共用这两块静态存储。 */
    static const UCHAR will_topic[] = TOPIC_STATUS;
    static UCHAR will_payload[] = "offline";

    NXD_ADDRESS broker_ip;
    broker_ip.nxd_ip_version = NX_IP_VERSION_V4;
    broker_ip.nxd_ip_address.v4 = NX_EX_PEER_IP;
    nx_example_format_ipv4(NX_EX_PEER_IP, broker_str, sizeof(broker_str));

    ULONG cycle = 0u;
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);
        if (link_up == NX_FALSE)
        {
            (void)tx_thread_sleep(example_ms_to_ticks(200u));
            continue;
        }

        /* 1. 断开连接时协议栈会清除遗嘱，每次发送 CONNECT 前都要重新设置。 */
        EXAMPLE_CHECK(nxd_mqtt_client_will_message_set(
            &g_mqtt, will_topic, (UINT)(sizeof(will_topic) - 1u), will_payload,
            (UINT)(sizeof(will_payload) - 1u), NX_TRUE, 1u));
        EXAMPLE_LOG_INFO(TAG, "connecting %s:%u with LWT(retain=1, QoS=1)...", broker_str,
                         NXD_MQTT_PORT);
        UINT rc = nxd_mqtt_client_connect(&g_mqtt, &broker_ip, NXD_MQTT_PORT, 30u, NX_TRUE,
                                          example_ms_to_ticks(3000u));
        if (rc != NXD_MQTT_SUCCESS)
        {
            EXAMPLE_LOG_WARN(TAG, "connect failed (0x%x), retrying...", rc);
            example_platform_heartbeat(cycle);
            for (UINT i = 0u; i < 150u; ++i)
            {
                (void)nx_example_link_poll(&g_ip, NULL);
                (void)tx_thread_sleep(example_ms_to_ticks(20u));
            }
            continue;
        }

        /* 2. 上线后立即发布保留消息 "online"（retain = NX_TRUE, QoS = 1），覆盖旧状态。 */
        static CHAR online_msg[] = "online";
        USHORT id = mqtt_ack_prepare(&g_mqtt);
        rc = nxd_mqtt_client_publish(&g_mqtt, TOPIC_STATUS, (UINT)(sizeof(TOPIC_STATUS) - 1u),
                                     online_msg, (UINT)(sizeof(online_msg) - 1u), NX_TRUE, 1u,
                                     example_ms_to_ticks(2000u));
        if (rc == NXD_MQTT_SUCCESS)
        {
            EXAMPLE_LOG_INFO(TAG, "retained online sent id=%u", (UINT)id);
            rc = mqtt_ack_wait(TAG, id);
        }

        /* 3. 交替发布 QoS0（最多一次、无 PUBACK）与 QoS1（至少一次、需等待 Broker PUBACK）。 */
        while (rc == NXD_MQTT_SUCCESS)
        {
            (void)nx_example_link_poll(&g_ip, &link_up);
            if (link_up == NX_FALSE)
            {
                break;
            }

            ++cycle;
            static CHAR qos0_msg[] = "{\"temp_c\":25}";
            rc = nxd_mqtt_client_publish(&g_mqtt, TOPIC_QOS0, (UINT)(sizeof(TOPIC_QOS0) - 1u),
                                         qos0_msg, (UINT)(sizeof(qos0_msg) - 1u), NX_FALSE, 0u,
                                         example_ms_to_ticks(2000u));
            if (rc != NXD_MQTT_SUCCESS)
            {
                break;
            }

            static CHAR qos1_msg[] = "{\"alarm\":\"heartbeat_ok\"}";
            id = mqtt_ack_prepare(&g_mqtt);
            rc = nxd_mqtt_client_publish(&g_mqtt, TOPIC_QOS1, (UINT)(sizeof(TOPIC_QOS1) - 1u),
                                         qos1_msg, (UINT)(sizeof(qos1_msg) - 1u), NX_FALSE, 1u,
                                         example_ms_to_ticks(2000u));
            if (rc == NXD_MQTT_SUCCESS)
            {
                EXAMPLE_LOG_INFO(TAG, "cycle=%lu QoS1 sent id=%u", cycle, (UINT)id);
                rc = mqtt_ack_wait(TAG, id);
            }
            if (rc != NXD_MQTT_SUCCESS)
            {
                break;
            }

            EXAMPLE_LOG_INFO(TAG, "cycle=%lu QoS0 & QoS1(PUBACK) ok", cycle);
            example_platform_heartbeat(cycle);

            for (UINT i = 0u; i < 150u; ++i)
            {
                (void)nx_example_link_poll(&g_ip, NULL);
                (void)tx_thread_sleep(example_ms_to_ticks(20u));
            }
        }

        if (rc != NXD_MQTT_SUCCESS)
        {
            EXAMPLE_LOG_WARN(TAG, "publish or ACK failed (rc=0x%x), reconnecting", rc);
        }
        /* 由协议栈清理未确认的发送包和会话定时器，重连复用同一个客户端。 */
        UINT disconnect_rc = nxd_mqtt_client_disconnect(&g_mqtt);
        if (disconnect_rc != NXD_MQTT_SUCCESS)
        {
            EXAMPLE_LOG_WARN(TAG, "disconnect failed (rc=0x%x)", disconnect_rc);
        }
        (void)tx_thread_sleep(example_ms_to_ticks(1000u));
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_mqtt_qos", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
