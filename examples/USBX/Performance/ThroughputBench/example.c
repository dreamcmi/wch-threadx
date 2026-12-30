/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief USBX 高速吞吐测试。CDC ACM 和 WinUSB 共用定长协议、数据和校验规则。
 */
#include "transport.h"

enum
{
    HOST_WRITE = 1u,
    HOST_READ = 2u,
    ECHO = 3u,
    REQUEST = 0x31425355u, /* USB1 */
    READY = 0x31594452u,   /* RDY1 */
    START = 0x31214f47u,   /* GO!1 */
    DONE = 0x31444e45u,    /* END1 */
    MAX_BYTES = BENCH_MAX_MIB * 1024u * 1024u
};

typedef struct
{
    uint32_t *words;
    ULONG length;
    uint32_t base;
} block_t;

static UX_EX_DMA_ALIGN uint32_t payload[2][BENCH_BLOCK_BYTES / sizeof(uint32_t)];
static UX_EX_DMA_ALIGN uint32_t frame[UX_EX_BULK_MPS / sizeof(uint32_t)];
static block_t blocks[2];

static TX_THREAD producer_thread, consumer_thread;
static EXAMPLE_STACK_ALIGN UCHAR producer_stack[BENCH_PRODUCER_STACK_BYTES];
static EXAMPLE_STACK_ALIGN UCHAR consumer_stack[BENCH_CONSUMER_STACK_BYTES];
static TX_SEMAPHORE available, pending;
static ULONG session;
static uint32_t direction;
static volatile UINT failed;
static uint32_t mismatches;

/** @brief 生产连续的小端 32 位序列，每轮起点由主机提供。 */
static void fill(const block_t *block)
{
    uint32_t *p = block->words;
#pragma GCC unroll 16
    for (ULONG i = 0; i < block->length / 4u; ++i)
        p[i] = block->base + i;
}

/** @brief 每个字都参与比对。正常流只累计差异，只有出错才复扫计数。 */
static void verify(const block_t *block)
{
    const uint32_t *p = block->words;
    uint32_t diff = 0;
#pragma GCC unroll 16
    for (ULONG i = 0; i < block->length / 4u; ++i)
        diff |= p[i] ^ (block->base + i);
    if (diff)
    {
        for (ULONG i = 0; i < block->length / 4u; ++i)
            mismatches += p[i] != (block->base + i);
    }
}

/** @brief 消费者独占 IN 数据传输或 OUT 校验，DMA 结束才归还缓冲。 */
static void consume(ULONG input)
{
    EXAMPLE_UNUSED(input);
    for (UINT index = 0u;; index ^= 1u)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&pending, TX_WAIT_FOREVER));
        block_t *block = &blocks[index];
        if (!failed)
        {
            if (direction != HOST_READ)
                verify(block);
            if (direction != HOST_WRITE &&
                transfer(session, 1, block->words, block->length, 0) != block->length)
                failed = 1u;
        }
        EXAMPLE_CHECK(tx_semaphore_put(&available));
    }
}

/** @brief 一轮只用一个方向和种子。首个读请求在 GO 前排好，禁止板端提前发数据。 */
static void run_round(uint32_t total, uint32_t seed)
{
    static UINT index;
    frame[0] = READY;
    if (transfer(session, 1, frame, 16u, 0) != 16u)
        return;
    if (direction == HOST_READ &&
        (transfer(session, 0, frame, sizeof(frame), 0) != 16u || frame[0] != START ||
         frame[1] != direction || frame[2] != total || frame[3] != seed))
        return;

    failed = 0u;
    mismatches = 0u;
    for (ULONG offset = 0u; offset < total && !failed;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&available, TX_WAIT_FOREVER));
        block_t *block = &blocks[index];
        block->words = payload[index];
        block->length = total - offset < BENCH_BLOCK_BYTES ? total - offset : BENCH_BLOCK_BYTES;
        block->base = seed + offset / 4u;
        if (failed || !active || session != generation ||
            (direction != HOST_READ &&
             transfer(session, 0, block->words, block->length, 0) != block->length))
        {
            failed = 1u;
            EXAMPLE_CHECK(tx_semaphore_put(&available));
            break;
        }
        if (direction == HOST_READ)
            fill(block);
        offset += block->length;
        index ^= 1u;
        EXAMPLE_CHECK(tx_semaphore_put(&pending));
        if (direction == HOST_READ)
            tx_thread_relinquish();
    }
    /* 一并收回两块，避免完成帧越过最后一笔 DMA 或下一轮改写会话。 */
    EXAMPLE_CHECK(tx_semaphore_get(&available, TX_WAIT_FOREVER));
    EXAMPLE_CHECK(tx_semaphore_get(&available, TX_WAIT_FOREVER));
    EXAMPLE_CHECK(tx_semaphore_put(&available));
    EXAMPLE_CHECK(tx_semaphore_put(&available));
    if (failed)
        return;
    frame[0] = DONE;
    frame[4] = mismatches;
    if (transfer(session, 1, frame, 20u, 0) == 20u && !mismatches)
        example_count += total;
}

/** @brief 命令只在空闲状态解析。拒绝未对齐、零长度及超出协议限制的请求。 */
static void produce(ULONG input)
{
    EXAMPLE_UNUSED(input);
    start_device();
    for (;;)
    {
        while (!active)
        {
            EXAMPLE_CHECK(tx_semaphore_get(&connected, TX_WAIT_FOREVER));
        }
        session = generation;
        if (transfer(session, 0, frame, sizeof(frame), 1) != 16u || frame[0] != REQUEST ||
            frame[1] < HOST_WRITE || frame[1] > ECHO || !frame[2] || frame[2] > MAX_BYTES ||
            frame[2] % 4096u)
        {
            tx_thread_sleep(1u);
            continue;
        }
        direction = frame[1];
        run_round(frame[2], frame[3]);
    }
}

/** @brief 创建生产和消费线程。收发线程同优先级，配置撤销由 USBX 控制线程处理。
 *  @return 首个 ThreadX 初始化错误或 TX_SUCCESS。
 */
UINT example_init(void)
{
    UINT status = tx_semaphore_create(&connected, "configured", 0u);
    if (status == TX_SUCCESS)
        status = tx_semaphore_create(&available, "free", 2u);
    if (status == TX_SUCCESS)
        status = tx_semaphore_create(&pending, "ready", 0u);
    if (status == TX_SUCCESS)
        status = tx_thread_create(&consumer_thread, "speed_tx", consume, 0u, consumer_stack,
                                  sizeof(consumer_stack), BENCH_THREAD_PRIORITY,
                                  UX_EX_CTRL_PRIORITY, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status == TX_SUCCESS)
        status = tx_thread_create(&producer_thread, "speed_rx", produce, 0u, producer_stack,
                                  sizeof(producer_stack), BENCH_THREAD_PRIORITY,
                                  UX_EX_CTRL_PRIORITY, TX_NO_TIME_SLICE, TX_AUTO_START);
    return status;
}
