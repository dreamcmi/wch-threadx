/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 互斥量保护共享复合数据结构示例：写线程分段更新多字段传感器记录（并在更新中途
 *        主动让出 CPU），高优先级读线程加锁拷贝整帧并校验一致性，彻底杜绝撕裂读/写。
 */
#include "tx_example_common.h"

#define TAG "TX_MTX_RES"

/** @brief 多字段共享复合记录：任意字段不同步都会导致 checksum 校验失败（撕裂读）。 */
typedef struct
{
    ULONG seq;
    ULONG temp_mc; /* 温度（毫摄氏度，如 25000 = 25.000 C） */
    ULONG volt_mv; /* 供电电压（毫伏，如 3300 = 3.300 V） */
    ULONG checksum;
} SensorRecord;

static TX_THREAD g_writer_thread;
static TX_THREAD g_reader_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_writer_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_reader_stack[TX_EX_STACK_SMALL];

static TX_MUTEX g_record_mutex;

/* 初始状态已是合法一致帧，确保读线程即使先于写线程运行也能读到一致快照。 */
static SensorRecord g_shared_record = {0u, 25000u, 3300u, 0u ^ 25000u ^ 3300u};

static volatile ULONG g_reads_verified = 0u;

/** @brief 计算传感器记录一致性校验字。
 *  @param rec 记录指针。
 *  @return 各数据字段按位异或后的校验字。
 */
static ULONG calc_record_checksum(const SensorRecord *rec)
{
    return rec->seq ^ rec->temp_mc ^ rec->volt_mv;
}

/** @brief 写线程（中优先级）：加锁后分两步写入复合结构，并在两步之间休眠制造高优先级抢占窗口。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void writer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG seq = 0u;

    for (;;)
    {
        ++seq;
        ULONG temp_mc = 24000u + (seq % 100u) * 50u;
        ULONG volt_mv = 3250u + (seq % 20u) * 5u;

        EXAMPLE_CHECK(tx_mutex_get(&g_record_mutex, TX_WAIT_FOREVER));

        /* 先写入前两个字段并故意休眠 20 ms：高优先级读线程将在此期间唤醒并尝试加锁。
           若没有互斥量保护，读线程会看到新 seq/temp 与旧 volt/checksum 混杂的撕裂数据。 */
        g_shared_record.seq = seq;
        g_shared_record.temp_mc = temp_mc;
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(20u)));

        g_shared_record.volt_mv = volt_mv;
        g_shared_record.checksum = calc_record_checksum(&g_shared_record);

        EXAMPLE_CHECK(tx_mutex_put(&g_record_mutex));

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(80u)));
    }
}

/** @brief 读线程（高优先级）：周期加锁拷贝完整快照后立即解锁，再在锁外校验与打印日志。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void reader_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_LOG_INFO(TAG, "shared composite record protection demo started");
    for (;;)
    {
        SensorRecord snapshot;

        /* 工程最佳实践：在锁内只做短小的结构体拷贝，把校验与日志打印放到解锁之后进行。 */
        EXAMPLE_CHECK(tx_mutex_get(&g_record_mutex, TX_WAIT_FOREVER));
        snapshot = g_shared_record;
        EXAMPLE_CHECK(tx_mutex_put(&g_record_mutex));

        EXAMPLE_ASSERT(snapshot.checksum == calc_record_checksum(&snapshot));
        g_reads_verified++;

        if ((g_reads_verified % 4u) == 0u)
        {
            example_platform_heartbeat(g_reads_verified);
            EXAMPLE_LOG_INFO(TAG, "verified=%lu seq=%lu temp=%lumC volt=%lumV torn=0",
                             g_reads_verified, snapshot.seq, snapshot.temp_mc, snapshot.volt_mv);
        }

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(50u)));
    }
}

/** @brief 创建数据保护互斥量与高优先级读线程、中优先级写线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    UINT status = tx_mutex_create(&g_record_mutex, "rec_mtx", TX_INHERIT);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_reader_thread, "reader", reader_thread_entry, 0u, g_reader_stack,
                              sizeof(g_reader_stack), TX_EX_PRIO_HIGH, TX_EX_PRIO_HIGH,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_writer_thread, "writer", writer_thread_entry, 0u, g_writer_stack,
                            sizeof(g_writer_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
