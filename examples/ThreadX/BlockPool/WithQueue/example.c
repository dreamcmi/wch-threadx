/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 块内存池与消息队列联合使用示例：定长消息块传递及入队失败防泄漏回滚释放。
 */
#include "tx_example_common.h"

#define TAG "TX_BLK_QUEUE"

_Static_assert(sizeof(void *) == sizeof(ULONG), "Pointer size must fit in TX_1_ULONG");

/* 块池容量（5 块）大于队列深度（3 槽），每轮突发 4 条消息以便稳定演练队列满时的防泄漏回滚路径。 */
#define POOL_BLOCK_COUNT 5u
#define QUEUE_CAPACITY 3u
#define BURST_COUNT 4u
#define MSG_DATA_BYTES 52u

/** @brief 64 字节定长消息块对象。 */
typedef struct work_msg_s
{
    ULONG msg_id;
    ULONG cmd;
    ULONG checksum;
    UCHAR data[MSG_DATA_BYTES];
} work_msg_t;

_Static_assert(sizeof(work_msg_t) == 64u, "work_msg_t should be 64 bytes");

static TX_BLOCK_POOL g_msg_pool;
static _Alignas(8) UCHAR g_msg_pool_mem[POOL_BLOCK_COUNT * (sizeof(work_msg_t) + sizeof(VOID *))];

static TX_QUEUE g_msg_queue;
static ULONG g_msg_q_storage[QUEUE_CAPACITY];

static TX_SEMAPHORE g_prod_go_sem;

static TX_THREAD g_producer_thread;
static TX_THREAD g_consumer_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_producer_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_consumer_stack[TX_EX_STACK_SMALL];

/* 统计因队列满而主动回滚释放的块数量，用于验证异常路径零泄漏。 */
static volatile ULONG g_rollback_freed = 0u;

/** @brief 计算定长消息载荷校验和。
 *  @param msg 消息指针。
 *  @return 32 位校验值。
 */
static ULONG msg_calc_sum(const work_msg_t *msg)
{
    ULONG sum = msg->msg_id ^ (msg->cmd << 16);
    for (ULONG i = 0u; i < MSG_DATA_BYTES; ++i)
    {
        sum += (ULONG)msg->data[i];
    }
    return sum;
}

/** @brief 生产者线程：每轮突发申请 4 块，前 3 块成功入队，第 4 块遇 TX_QUEUE_FULL 立刻回滚释放。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void producer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG next_id = 0u;

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_prod_go_sem, TX_WAIT_FOREVER));

        for (ULONG i = 0u; i < BURST_COUNT; ++i)
        {
            VOID *raw_blk = TX_NULL;
            EXAMPLE_CHECK(tx_block_allocate(&g_msg_pool, &raw_blk, TX_NO_WAIT));
            work_msg_t *msg = (work_msg_t *)raw_blk;

            ++next_id;
            msg->msg_id = next_id;
            msg->cmd = 0x100u + i;
            for (ULONG j = 0u; j < MSG_DATA_BYTES; ++j)
            {
                msg->data[j] = (UCHAR)((next_id + j) & 0xFFu);
            }
            msg->checksum = msg_calc_sum(msg);

            UINT status = tx_queue_send(&g_msg_queue, &msg, TX_NO_WAIT);
            if (status == TX_SUCCESS)
            {
                /* 入队成功：所有权已移交给队列/消费者，立即清空本地指针。 */
                msg = NULL;
            }
            else
            {
                /* 关键防泄漏路径：入队失败时所有权仍在生产者手中，必须立刻调用 tx_block_release()！
                 */
                EXAMPLE_CHECK_STATUS(status, TX_QUEUE_FULL);
                EXAMPLE_CHECK(tx_block_release(msg));
                msg = NULL;
                g_rollback_freed++;
                EXAMPLE_LOG_WARN(TAG, "queue full on id=%lu -> rolled back & released (drops=%lu)",
                                 next_id, g_rollback_freed);
            }
        }
    }
}

/** @brief 消费者线程（高优先级）：周期排空消息队列，校验后归还每个块，并断言池余量 100% 恢复。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void consumer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;
    ULONG consumed_total = 0u;

    for (;;)
    {
        ULONG avail = 0u;
        ULONG total = 0u;

        ++round;

        /* 放行生产者突发写入 4 条（3 条入队 + 1 条触发队列满回滚），再开始消费。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_prod_go_sem));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(80u)));

        ULONG drained = 0u;
        work_msg_t *msg = NULL;
        while (tx_queue_receive(&g_msg_queue, &msg, TX_NO_WAIT) == TX_SUCCESS)
        {
            EXAMPLE_ASSERT(msg != NULL);
            EXAMPLE_ASSERT(msg->checksum == msg_calc_sum(msg));

            /* 消费完毕立即归还块内存池。 */
            EXAMPLE_CHECK(tx_block_release(msg));
            msg = NULL;
            ++drained;
            ++consumed_total;
        }

        EXAMPLE_ASSERT(drained == QUEUE_CAPACITY);
        EXAMPLE_ASSERT(g_rollback_freed == round);

        /* 核心不变量校验：正常消费与异常回滚路径均归还完毕，块池余量必须恢复为 5/5（零泄漏）。 */
        EXAMPLE_CHECK(tx_block_pool_info_get(&g_msg_pool, TX_NULL, &avail, &total, TX_NULL, TX_NULL,
                                             TX_NULL));
        EXAMPLE_ASSERT(avail == total);
        EXAMPLE_ASSERT(total == POOL_BLOCK_COUNT);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu consumed=%lu rollbacks=%lu pool_avail=%lu/%lu (no leak)",
                         round, consumed_total, g_rollback_freed, avail, total);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(350u)));
    }
}

/** @brief 创建定长块池、指针队列、同步信号量以及生产/消费线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_block_pool_create(&g_msg_pool, "msg_blk_pool", sizeof(work_msg_t),
                                       g_msg_pool_mem, sizeof(g_msg_pool_mem));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_queue_create(&g_msg_queue, "msg_blk_queue", TX_1_ULONG, g_msg_q_storage,
                             sizeof(g_msg_q_storage));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_semaphore_create(&g_prod_go_sem, "blk_q_go", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_consumer_thread, "blk_q_cons", consumer_thread_entry, 0u,
                              g_consumer_stack, sizeof(g_consumer_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_producer_thread, "blk_q_prod", producer_thread_entry, 0u,
                            g_producer_stack, sizeof(g_producer_stack), TX_EX_PRIO_MEDIUM,
                            TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
}
