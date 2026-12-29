/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 零拷贝数据传递示例：TX_BLOCK_POOL 分配大数据帧 -> 指针入队 ->
 * 消费者处理后归还块池。
 */
#include "tx_example_common.h"

#define TAG "TX_Q_ZCOPY"

_Static_assert(sizeof(void *) == sizeof(ULONG), "Pointer size must fit in TX_1_ULONG");

#define FRAME_POOL_COUNT 4u
#define FRAME_PAYLOAD_BYTES 116u

/** @brief 128 字节大数据帧（远超 TX_QUEUE 64 字节值拷贝上限，适合零拷贝传递）。 */
typedef struct data_frame_s
{
    ULONG frame_id;
    ULONG payload_len;
    ULONG checksum;
    UCHAR payload[FRAME_PAYLOAD_BYTES];
} data_frame_t;

_Static_assert(sizeof(data_frame_t) == 128u, "data_frame_t should be 128 bytes");

/* 块池每个块额外需要 sizeof(VOID *) 的内部链表头，按此公式确保刚好切出 FRAME_POOL_COUNT 块。 */
static TX_BLOCK_POOL g_frame_pool;
static _Alignas(8) UCHAR
    g_frame_pool_mem[FRAME_POOL_COUNT * (sizeof(data_frame_t) + sizeof(VOID *))];

static TX_QUEUE g_frame_queue;
static ULONG g_queue_storage[FRAME_POOL_COUNT];

static TX_THREAD g_producer_thread;
static TX_THREAD g_consumer_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_producer_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_consumer_stack[TX_EX_STACK_SMALL];

/** @brief 计算载荷校验和。
 *  @param data 载荷首地址。
 *  @param len 载荷字节数。
 *  @return 32 位累加异或校验值。
 */
static ULONG frame_checksum(const UCHAR *data, ULONG len)
{
    ULONG acc = 0x55AA33CCUL;
    for (ULONG i = 0u; i < len; ++i)
    {
        acc = (acc * 33u) ^ (ULONG)data[i];
    }
    return acc;
}

/** @brief 生产者线程：O(1) 从块池申请帧缓冲，填充载荷后仅把 4 字节指针压入队列。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void producer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG frame_id = 0u;

    for (;;)
    {
        VOID *raw_block = TX_NULL;

        /* 1. 从块内存池 O(1) 申请一块 128 字节固定缓冲区；池空时自动阻塞背压。 */
        EXAMPLE_CHECK(tx_block_allocate(&g_frame_pool, &raw_block, TX_WAIT_FOREVER));
        data_frame_t *frame = (data_frame_t *)raw_block;

        ++frame_id;
        frame->frame_id = frame_id;
        frame->payload_len = FRAME_PAYLOAD_BYTES;
        for (ULONG i = 0u; i < FRAME_PAYLOAD_BYTES; ++i)
        {
            frame->payload[i] = (UCHAR)((frame_id * 7u + i) & 0xFFu);
        }
        frame->checksum = frame_checksum(frame->payload, frame->payload_len);

        /* 2. 零拷贝投递：队列中仅传递 4 字节指针，不拷贝 128 字节帧体。 */
        UINT status = tx_queue_send(&g_frame_queue, &frame, TX_WAIT_FOREVER);
        if (status != TX_SUCCESS)
        {
            /* 异常防泄漏：若入队失败，所有权仍在生产者手中，必须立刻归还块池。 */
            EXAMPLE_CHECK(tx_block_release(frame));
            EXAMPLE_CHECK(status);
        }

        /* 3. 成功入队后放弃本地指针，严禁再读写帧内存。 */
        frame = NULL;
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(300u)));
    }
}

/** @brief 消费者线程：取出指针后原地校验 116 字节载荷，处理完立即通过 tx_block_release() 归还。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void consumer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG expected_id = 1u;

    for (;;)
    {
        data_frame_t *frame = NULL;
        ULONG avail_before = 0u;
        ULONG avail_after = 0u;

        EXAMPLE_CHECK(tx_queue_receive(&g_frame_queue, &frame, TX_WAIT_FOREVER));
        EXAMPLE_ASSERT(frame != NULL);
        EXAMPLE_ASSERT(frame->frame_id == expected_id);
        EXAMPLE_ASSERT(frame->payload_len == FRAME_PAYLOAD_BYTES);
        EXAMPLE_ASSERT(frame->checksum == frame_checksum(frame->payload, frame->payload_len));
        ++expected_id;

        ULONG id = frame->frame_id;
        ULONG crc = frame->checksum;
        const void *addr = (const void *)frame;

        EXAMPLE_CHECK(tx_block_pool_info_get(&g_frame_pool, TX_NULL, &avail_before, TX_NULL,
                                             TX_NULL, TX_NULL, TX_NULL));

        /* 原地处理完毕，将块直接归还 TX_BLOCK_POOL（无需传入 pool 句柄）。 */
        EXAMPLE_CHECK(tx_block_release(frame));
        frame = NULL;

        EXAMPLE_CHECK(tx_block_pool_info_get(&g_frame_pool, TX_NULL, &avail_after, TX_NULL, TX_NULL,
                                             TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(avail_after == avail_before + 1u);

        example_platform_heartbeat(id);
        EXAMPLE_LOG_INFO(TAG, "zero-copy frame=%lu ptr=%p crc=0x%08lx pool_avail=%lu->%lu", id,
                         addr, crc, avail_before, avail_after);
    }
}

/** @brief 创建固定块内存池、指针队列以及生产/消费线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_block_pool_create(&g_frame_pool, "frame_pool", sizeof(data_frame_t),
                                       g_frame_pool_mem, sizeof(g_frame_pool_mem));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_queue_create(&g_frame_queue, "frame_queue", TX_1_ULONG, g_queue_storage,
                             sizeof(g_queue_storage));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_consumer_thread, "zc_cons", consumer_thread_entry, 0u,
                              g_consumer_stack, sizeof(g_consumer_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_producer_thread, "zc_prod", producer_thread_entry, 0u,
                            g_producer_stack, sizeof(g_producer_stack), TX_EX_PRIO_MEDIUM,
                            TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
}
