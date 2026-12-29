/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 结构化传感器数据日志示例：连续记录固定格式采样帧并回放统计校验。
 */
#include "fx_example_common.h"

#define TAG "FX_DATALOG"
#define LOG_MAGIC 0x53454E53UL /* "SENS" */
#define LOG_SAMPLE_COUNT 32u

typedef struct
{
    ULONG magic;
    ULONG seq;
    ULONG timestamp_ms;
    LONG temp_c_x100;
    ULONG voltage_mv;
    ULONG crc32;
} SENSOR_SAMPLE;

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;
static FX_FILE g_file;

/** @brief 工作线程入口：生成 32 条模拟温压采样记录落盘，再顺序回放校验并输出统计摘要。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG actual = 0u;

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_LOG"));
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "SENSOR.LOG"));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "SENSOR.LOG", FX_OPEN_FOR_WRITE));

    /* 1. 连续写入 32 条带 CRC-32 校验的结构化采样记录。 */
    for (ULONG i = 0u; i < LOG_SAMPLE_COUNT; ++i)
    {
        SENSOR_SAMPLE sample;
        sample.magic = LOG_MAGIC;
        sample.seq = i + 1u;
        sample.timestamp_ms = example_ticks_to_ms(tx_time_get()) + i * 100u;
        sample.temp_c_x100 = 2450L + (LONG)((i % 7u) * 35u) - 70L;
        sample.voltage_mv = 3290u + (i % 5u) * 5u;
        sample.crc32 = fx_ex_crc32_update(0u, &sample, offsetof(SENSOR_SAMPLE, crc32));

        EXAMPLE_CHECK(fx_file_write(&g_file, &sample, (ULONG)sizeof(sample)));
    }
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_CHECK(fx_media_flush(&g_vol.media));
    EXAMPLE_LOG_INFO(TAG, "logged %u samples (%lu B)", LOG_SAMPLE_COUNT,
                     (ULONG)(LOG_SAMPLE_COUNT * sizeof(SENSOR_SAMPLE)));

    /* 2. 重新打开回放全部采样记录，校验魔数、单调序号与 CRC-32 并统计极值。 */
    LONG min_temp = 100000L;
    LONG max_temp = -100000L;
    LONG sum_temp = 0L;
    ULONG count = 0u;

    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "SENSOR.LOG", FX_OPEN_FOR_READ));
    for (;;)
    {
        SENSOR_SAMPLE sample;
        UINT status = fx_file_read(&g_file, &sample, (ULONG)sizeof(sample), &actual);
        if (status == FX_END_OF_FILE)
        {
            break;
        }
        EXAMPLE_CHECK(status);
        EXAMPLE_ASSERT(actual == (ULONG)sizeof(sample));
        EXAMPLE_ASSERT(sample.magic == LOG_MAGIC);
        EXAMPLE_ASSERT(sample.seq == count + 1u);
        ULONG expected_crc = fx_ex_crc32_update(0u, &sample, offsetof(SENSOR_SAMPLE, crc32));
        EXAMPLE_ASSERT(sample.crc32 == expected_crc);

        if (sample.temp_c_x100 < min_temp)
        {
            min_temp = sample.temp_c_x100;
        }
        if (sample.temp_c_x100 > max_temp)
        {
            max_temp = sample.temp_c_x100;
        }
        sum_temp += sample.temp_c_x100;
        ++count;
    }
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_ASSERT(count == LOG_SAMPLE_COUNT);

    EXAMPLE_LOG_INFO(TAG, "replayed=%lu temp_x100(min=%ld max=%ld avg=%ld)", count, min_temp,
                     max_temp, sum_temp / (LONG)count);
    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: DataLogger verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建数据日志示例线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_datalog", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
