/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 队列按值拷贝传递结构体示例：使用 _Static_assert 校验结构体尺寸与 ULONG 对齐。
 */
#include "tx_example_common.h"

#define TAG "TX_Q_STRUCT"

/** @brief 通过消息队列按值拷贝传递的传感器采样帧（恰好 16 字节 = TX_4_ULONG）。 */
typedef struct sensor_frame_s
{
    ULONG seq;            /* 递增采样序号 */
    ULONG timestamp_tick; /* 采集时刻系统 Tick */
    int32_t temp_centi_c; /* 温度（0.01 摄氏度，例如 2535 表示 25.35 C） */
    uint32_t checksum;    /* 帧校验和，用于验证值拷贝完整性 */
} sensor_frame_t;

/* ThreadX 队列消息以 32 位 ULONG 为单位拷贝，上限为 TX_16_ULONG（64 字节）。 */
_Static_assert((sizeof(sensor_frame_t) % sizeof(ULONG)) == 0u,
               "sensor_frame_t size must be a multiple of ULONG");
_Static_assert((sizeof(sensor_frame_t) / sizeof(ULONG)) >= TX_1_ULONG &&
                   (sizeof(sensor_frame_t) / sizeof(ULONG)) <= TX_16_ULONG,
               "sensor_frame_t exceeds ThreadX queue message size range");

#define FRAME_MSG_WORDS ((UINT)(sizeof(sensor_frame_t) / sizeof(ULONG)))
#define QUEUE_CAPACITY 6u

static TX_QUEUE g_frame_queue;
static ULONG g_queue_storage[QUEUE_CAPACITY * (sizeof(sensor_frame_t) / sizeof(ULONG))];

static TX_THREAD g_sensor_thread;
static TX_THREAD g_display_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_sensor_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_display_stack[TX_EX_STACK_SMALL];

/** @brief 计算采样帧的简单异或加权校验和。
 *  @param frame 待校验的采样帧指针。
 *  @return 32 位校验值。
 */
static uint32_t frame_calc_checksum(const sensor_frame_t *frame)
{
    uint32_t acc = 0xA5A55A5Au;
    acc ^= (uint32_t)frame->seq * 0x01010101u;
    acc ^= (uint32_t)frame->timestamp_tick + 0x13579BDFu;
    acc ^= (uint32_t)frame->temp_centi_c;
    return acc;
}

/** @brief 采集线程：在栈上构造结构体，入队后立即覆写本地副本以验证值拷贝隔离。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void sensor_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG seq = 0u;

    for (;;)
    {
        sensor_frame_t frame;
        ++seq;
        frame.seq = seq;
        frame.timestamp_tick = tx_time_get();
        frame.temp_centi_c = 2500 + (int32_t)((seq % 20u) * 15u);
        frame.checksum = frame_calc_checksum(&frame);

        /* 按值将 4 个 ULONG 拷贝进队列缓冲区。 */
        EXAMPLE_CHECK(tx_queue_send(&g_frame_queue, &frame, TX_WAIT_FOREVER));

        /* 入队完成后立即清零栈上副本，证明接收方拿到的是独立拷贝而非共享栈内存。 */
        memset(&frame, 0, sizeof(frame));

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(400u)));
    }
}

/** @brief 消费线程：按值接收完整结构体并校验数据与校验和。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void display_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG expected_seq = 1u;

    for (;;)
    {
        sensor_frame_t rx_frame;
        memset(&rx_frame, 0, sizeof(rx_frame));

        EXAMPLE_CHECK(tx_queue_receive(&g_frame_queue, &rx_frame, TX_WAIT_FOREVER));
        EXAMPLE_ASSERT(rx_frame.seq == expected_seq);
        EXAMPLE_ASSERT(rx_frame.checksum == frame_calc_checksum(&rx_frame));
        ++expected_seq;

        example_platform_heartbeat(rx_frame.seq);
        EXAMPLE_LOG_INFO(TAG, "frame seq=%lu tick=%lu temp=%ld.%02luC crc=0x%08lx", rx_frame.seq,
                         rx_frame.timestamp_tick, (LONG)(rx_frame.temp_centi_c / 100),
                         (ULONG)(rx_frame.temp_centi_c % 100), (ULONG)rx_frame.checksum);
    }
}

/** @brief 创建结构体队列及采集/消费线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_queue_create(&g_frame_queue, "struct_queue", FRAME_MSG_WORDS, g_queue_storage,
                                  sizeof(g_queue_storage));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_display_thread, "q_disp", display_thread_entry, 0u,
                              g_display_stack, sizeof(g_display_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_sensor_thread, "q_sensor", sensor_thread_entry, 0u, g_sensor_stack,
                            sizeof(g_sensor_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
