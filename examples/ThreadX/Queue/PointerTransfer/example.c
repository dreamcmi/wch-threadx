/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 队列传递静态缓冲区指针示例：利用空闲队列与工作队列实现清晰的所有权移交与回收。
 */
#include "tx_example_common.h"

#define TAG "TX_Q_PTR"

/* RV32 平台指针宽度为 4 字节，恰好占用 TX_1_ULONG 队列槽位。 */
_Static_assert(sizeof(void *) == sizeof(ULONG), "Pointer size must fit in TX_1_ULONG");

#define BUF_POOL_COUNT 4u
#define PAYLOAD_BYTES 64u

/** @brief 静态分配的大容量数据包对象（超过队列 64 字节值拷贝上限）。 */
typedef struct packet_buf_s
{
    ULONG seq;
    ULONG length;
    ULONG checksum;
    UCHAR payload[PAYLOAD_BYTES];
} packet_buf_t;

static packet_buf_t g_packet_pool[BUF_POOL_COUNT];

/* 双队列模型：g_free_queue 存放空闲缓冲区指针，g_work_queue 存放待处理缓冲区指针。 */
static TX_QUEUE g_free_queue;
static TX_QUEUE g_work_queue;
static ULONG g_free_q_storage[BUF_POOL_COUNT];
static ULONG g_work_q_storage[BUF_POOL_COUNT];

static TX_THREAD g_producer_thread;
static TX_THREAD g_consumer_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_producer_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_consumer_stack[TX_EX_STACK_SMALL];

/** @brief 计算数据包载荷累加校验和。
 *  @param data 载荷首地址。
 *  @param len 载荷长度（字节）。
 *  @return 校验和。
 */
static ULONG calc_payload_sum(const UCHAR *data, ULONG len)
{
    ULONG sum = 0u;
    for (ULONG i = 0u; i < len; ++i)
    {
        sum += (ULONG)data[i];
    }
    return sum;
}

/** @brief 生产者线程：从空闲队列获取所有权 -> 填充载荷 -> 指针入工作队列 -> 放弃本地引用。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void producer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG seq = 0u;

    for (;;)
    {
        packet_buf_t *pkt = NULL;

        /* 1. 从空闲队列取出一块静态缓冲区指针，此时生产者拥有该缓冲区的独占写权。 */
        EXAMPLE_CHECK(tx_queue_receive(&g_free_queue, &pkt, TX_WAIT_FOREVER));
        EXAMPLE_ASSERT(pkt != NULL);

        ++seq;
        pkt->seq = seq;
        pkt->length = PAYLOAD_BYTES;
        for (ULONG i = 0u; i < PAYLOAD_BYTES; ++i)
        {
            pkt->payload[i] = (UCHAR)((seq + i) & 0xFFu);
        }
        pkt->checksum = calc_payload_sum(pkt->payload, pkt->length);

        /* 2. 注意传入的是 &pkt（指针变量的地址），队列仅拷贝 4 字节指针值本身。 */
        EXAMPLE_CHECK(tx_queue_send(&g_work_queue, &pkt, TX_WAIT_FOREVER));

        /* 3. 所有权已移交消费者，立即置空本地指针防止误写悬垂引用（use-after-handover）。 */
        pkt = NULL;

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(350u)));
    }
}

/** @brief 消费者线程：从工作队列获取指针所有权 -> 校验数据 -> 归还指针到空闲队列。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void consumer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG expected_seq = 1u;

    for (;;)
    {
        packet_buf_t *pkt = NULL;
        ULONG free_slots = 0u;

        /* 接收指针所有权。 */
        EXAMPLE_CHECK(tx_queue_receive(&g_work_queue, &pkt, TX_WAIT_FOREVER));
        EXAMPLE_ASSERT(pkt != NULL);
        EXAMPLE_ASSERT(pkt->seq == expected_seq);
        EXAMPLE_ASSERT(pkt->checksum == calc_payload_sum(pkt->payload, pkt->length));
        ++expected_seq;

        ULONG seq = pkt->seq;
        ULONG len = pkt->length;
        const void *addr = (const void *)pkt;

        /* 处理完毕后将缓冲区指针原样归还空闲队列，完成所有权闭环。 */
        EXAMPLE_CHECK(tx_queue_send(&g_free_queue, &pkt, TX_WAIT_FOREVER));
        pkt = NULL;

        EXAMPLE_CHECK(tx_queue_info_get(&g_free_queue, TX_NULL, &free_slots, TX_NULL, TX_NULL,
                                        TX_NULL, TX_NULL));
        example_platform_heartbeat(seq);
        EXAMPLE_LOG_INFO(TAG, "handled pkt=%p seq=%lu len=%lu free_bufs=%lu", addr, seq, len,
                         free_slots);
    }
}

/** @brief 创建空闲/工作双队列，预装全部静态缓冲区指针并启动线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_queue_create(&g_free_queue, "free_ptr_q", TX_1_ULONG, g_free_q_storage,
                                  sizeof(g_free_q_storage));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_queue_create(&g_work_queue, "work_ptr_q", TX_1_ULONG, g_work_q_storage,
                             sizeof(g_work_q_storage));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    /* 启动前将全部静态缓冲区地址压入空闲队列，作为初始所有权池。 */
    for (ULONG i = 0u; i < BUF_POOL_COUNT; ++i)
    {
        packet_buf_t *ptr = &g_packet_pool[i];
        status = tx_queue_send(&g_free_queue, &ptr, TX_NO_WAIT);
        if (status != TX_SUCCESS)
        {
            return status;
        }
    }

    status = tx_thread_create(&g_consumer_thread, "q_ptr_cons", consumer_thread_entry, 0u,
                              g_consumer_stack, sizeof(g_consumer_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_producer_thread, "q_ptr_prod", producer_thread_entry, 0u,
                            g_producer_stack, sizeof(g_producer_stack), TX_EX_PRIO_MEDIUM,
                            TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
}
