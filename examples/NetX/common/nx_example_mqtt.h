/**
 * SPDX-License-Identifier: Apache-2.0
 * @file nx_example_mqtt.h
 * @brief 明文 MQTT 示例共用的应答等待与限长消息接收。每个镜像只创建一个客户端。
 */
#ifndef NX_EXAMPLE_MQTT_H
#define NX_EXAMPLE_MQTT_H

#include "nx_example_common.h"
#include "nxd_mqtt_client.h"

/* 每次最多等待一个 SUBACK 或 PUBACK，发送者只有应用线程。 */
static TX_QUEUE g_ack_queue;
static ULONG g_ack_slot;
static UINT g_ack_type;

/** @brief 在 MQTT 线程中转交已由协议栈匹配的应答编号，不保留或释放协议栈的发送包。 */
static VOID mqtt_ack_notify(NXD_MQTT_CLIENT *client, UINT type, USHORT id, NX_PACKET *packet,
                            VOID *context)
{
    EXAMPLE_UNUSED(client);
    EXAMPLE_UNUSED(packet);
    EXAMPLE_UNUSED(context);
    if (type == g_ack_type)
    {
        ULONG value = id;
        (void)tx_queue_send(&g_ack_queue, &value, TX_NO_WAIT);
    }
}

/** @brief 在创建客户端后、首次连接前安装当前 NetX Duo 提供的 ACK 通知。 */
static inline void mqtt_ack_init(NXD_MQTT_CLIENT *client, UINT type)
{
    EXAMPLE_CHECK(
        tx_queue_create(&g_ack_queue, "mqtt_ack", TX_1_ULONG, &g_ack_slot, sizeof(g_ack_slot)));
    g_ack_type = type;
    client->nxd_mqtt_ack_receive_notify = mqtt_ack_notify;
    client->nxd_mqtt_ack_receive_context = NX_NULL;
}

/** @brief 在提交请求前保存下一条报文的编号，避免遗漏先于发送函数返回的应答。 */
static inline USHORT mqtt_ack_prepare(NXD_MQTT_CLIENT *client)
{
    EXAMPLE_CHECK(tx_queue_flush(&g_ack_queue));
    return (USHORT)client->nxd_mqtt_client_packet_identifier;
}

/** @brief 最多等待两秒。SUBACK 回调只提供报文编号，不能据此判断授予的 QoS。 */
static inline UINT mqtt_ack_wait(const char *tag, USHORT expected)
{
    ULONG actual = 0u;
    const char *name = g_ack_type == MQTT_CONTROL_PACKET_TYPE_SUBACK ? "SUBACK" : "PUBACK";
    UINT rc = tx_queue_receive(&g_ack_queue, &actual, example_ms_to_ticks(2000u));
    if (rc != TX_SUCCESS || actual != expected)
    {
        EXAMPLE_LOG_WARN(tag, "%s missing expected=%u got=%lu rc=0x%x", name, (UINT)expected,
                         actual, rc);
        return NXD_MQTT_COMMUNICATION_FAILURE;
    }
    EXAMPLE_LOG_INFO(tag, "%s received id=%lu", name, actual);
    return NXD_MQTT_SUCCESS;
}

/** @brief 从应用线程排空接收队列，保留 63 字节主题和 512 字节正文，日志只展示正文开头。 */
static inline void mqtt_drain_messages(NXD_MQTT_CLIENT *client, const char *tag)
{
    static UCHAR topic[64];
    static UCHAR payload[513];
    for (;;)
    {
        UINT topic_len = 0u;
        UINT len = 0u;
        NX_PACKET *dropped = NX_NULL;
        /* ThreadX 互斥量允许同一线程重复获取。让检测与移除处于同一临界区，
           避免后台断线清理或接收新消息时操作了另一条消息。 */
        EXAMPLE_CHECK(tx_mutex_get(client->nxd_mqtt_client_mutex_ptr, TX_WAIT_FOREVER));
        UINT rc = nxd_mqtt_client_message_get(client, topic, sizeof(topic) - 1u, &topic_len,
                                              payload, sizeof(payload) - 1u, &len);
        if (rc == NXD_MQTT_INSUFFICIENT_BUFFER_SPACE && client->message_receive_queue_head)
        {
            /* 6.5.2 在缓冲不足时保留队首，未提供跳过接口。只摘下这一条，
               与上游 message_get 成功出队时一样维护链首、链尾和深度。 */
            dropped = client->message_receive_queue_head;
            client->message_receive_queue_head = dropped->nx_packet_queue_next;
            if (client->message_receive_queue_tail == dropped)
            {
                client->message_receive_queue_tail = NX_NULL;
            }
            --client->message_receive_queue_depth;
            dropped->nx_packet_queue_next = NX_NULL;
        }
        EXAMPLE_CHECK(tx_mutex_put(client->nxd_mqtt_client_mutex_ptr));
        if (dropped != NX_NULL)
        {
            EXAMPLE_CHECK(nx_packet_release(dropped));
            EXAMPLE_LOG_WARN(tag, "rx oversize dropped (topic max=63 payload max=512)");
            continue;
        }
        if (rc == NXD_MQTT_NO_MESSAGE)
        {
            return;
        }
        if (rc != NXD_MQTT_SUCCESS)
        {
            EXAMPLE_LOG_WARN(tag, "message_get error=0x%x", rc);
            return;
        }
        topic[topic_len] = '\0';
        payload[len < 16u ? len : 16u] = '\0';
        EXAMPLE_LOG_INFO(tag, "rx topic=%s payload=%s (%u B)", (const char *)topic,
                         (const char *)payload, len);
    }
}

#endif /* NX_EXAMPLE_MQTT_H */
