/**
 * SPDX-License-Identifier: Apache-2.0
 * @file tracex_example_common.h
 * @brief TraceX 示例公共辅助接口：解析 TX_TRACE_HEADER、统计事件分布并生成 .trx 导出指引。
 * @details 注意区分两层概念：
 *          1. MCU 端 ThreadX Event Trace（TX_ENABLE_EVENT_TRACE 与 tx_trace_*
 * API）：负责将内核事件写入片内 RAM 环形缓冲。
 *          2. PC 端 Eclipse ThreadX TraceX GUI：负责打开从 MCU 导出的 .trx
 * 原始二进制文件并绘制图形化时间轴。
 */
#ifndef TRACEX_EXAMPLE_COMMON_H
#define TRACEX_EXAMPLE_COMMON_H

#include "example_common.h"
#include "tx_trace.h"

#ifndef TX_ENABLE_EVENT_TRACE
#error "TraceX examples require TX_ENABLE_EVENT_TRACE"
#endif

/* 按目标芯片 RAM 适配缓冲区容量与对象表项数；常规芯片默认 4096 B / 16 项。 */
#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 8)
#define TRACEX_EX_BUFFER_SIZE 1536u
#define TRACEX_EX_OBJ_COUNT 8u
#define TRACEX_EX_STACK_SMALL TX_MINIMUM_STACK
#define TRACEX_EX_STACK_MEDIUM TX_MINIMUM_STACK
#elif defined(WCH_RAM_KB) && (WCH_RAM_KB <= 16)
#define TRACEX_EX_BUFFER_SIZE 2048u
#define TRACEX_EX_OBJ_COUNT 12u
#define TRACEX_EX_STACK_SMALL 1024u
#define TRACEX_EX_STACK_MEDIUM 1024u
#else
#define TRACEX_EX_BUFFER_SIZE 4096u
#define TRACEX_EX_OBJ_COUNT 16u
#define TRACEX_EX_STACK_SMALL 1024u
#define TRACEX_EX_STACK_MEDIUM 1536u
#endif

/* 中断及同步示例单批约 50 条事件，给节拍等异步事件留出额外槽位。 */
#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 16)
#define TRACEX_EX_BURST_SIZE 2560u
#else
#define TRACEX_EX_BURST_SIZE TRACEX_EX_BUFFER_SIZE
#endif

/** @brief TraceX 示例统一教学优先级定义（数值越小优先级越高）。 */
enum
{
    TRACEX_PRIO_HIGHEST = 4u,
    TRACEX_PRIO_HIGH = 6u,
    TRACEX_PRIO_MEDIUM = 10u,
    TRACEX_PRIO_LOW = 14u,
    TRACEX_PRIO_LOWEST = 18u
};

/** @brief 从片内 .trx 缓冲区解析出的结构化统计信息。 */
typedef struct
{
    ULONG header_id;         /**< 头部魔数，有效时为 TX_TRACE_VALID (0x54585442 "TXTB")。 */
    ULONG timer_mask;        /**< 时间戳有效位掩码。 */
    ULONG base_addr;         /**< 追踪缓冲区在 MCU 内存中的基址。 */
    ULONG buffer_bytes;      /**< 缓冲区总字节数。 */
    ULONG registry_capacity; /**< 对象注册表总槽位数。 */
    ULONG registry_used;     /**< 当前已登记的内核对象数。 */
    ULONG event_capacity;    /**< 环形事件区可容纳的最大记录条数。 */
    ULONG valid_events;      /**< 当前已写入的有效事件记录条数。 */
    ULONG current_index;     /**< 环形写指针对应的当前下标（下一条将被覆写的位置）。 */
    ULONG checksum_fnv1a;    /**< 整个缓冲区的 32 位 FNV-1a 校验和，用于核对导出完整性。 */
} tracex_example_stats_t;

/** @brief 解析追踪缓冲区头部、对象表及事件槽位统计信息。
 *  @param buf 追踪缓冲区首地址（建议先调用 tx_trace_disable() 冻结后再解析）。
 *  @param buf_size 缓冲区总字节数。
 *  @param out 输出统计结构体指针。
 *  @return TX_SUCCESS 表示头部合法且解析完成；TX_NOT_DONE 表示尚未启用或头部魔数无效。
 */
UINT tracex_example_inspect(const UCHAR *buf, ULONG buf_size, tracex_example_stats_t *out);

/** @brief 统计缓冲区中指定事件 ID 出现的次数。
 *  @param buf 追踪缓冲区首地址。
 *  @param buf_size 缓冲区总字节数。
 *  @param event_id 目标事件 ID（如 TX_TRACE_SEMAPHORE_PUT 或自定义用户事件 ID）。
 *  @return 匹配的有效记录条数。
 */
ULONG tracex_example_count_event(const UCHAR *buf, ULONG buf_size, ULONG event_id);

/** @brief 按事件 ID 及指定信息字段统计记录，区分同类事件所属的对象、中断号或实验阶段。
 *  @param buf 已冻结的追踪缓冲区。
 *  @param buf_size 缓冲区总字节数。
 *  @param event_id 要匹配的事件 ID。
 *  @param field 字段号，1 表示 Info 1，2 表示 Info 2。
 *  @param value 要匹配的字段值。
 *  @return 匹配记录数，字段号无效时返回 0。
 */
ULONG tracex_example_count_field(const UCHAR *buf, ULONG buf_size, ULONG event_id, UINT field,
                                 ULONG value);

/** @brief 统计缓冲区中事件 ID 落在闭区间 [min_id, max_id] 内的有效记录数。
 *  @param buf 追踪缓冲区首地址。
 *  @param buf_size 缓冲区总字节数。
 *  @param min_id 最小事件 ID（含）。
 *  @param max_id 最大事件 ID（含）。
 *  @return 区间内匹配的有效记录条数。
 */
ULONG tracex_example_count_range(const UCHAR *buf, ULONG buf_size, ULONG min_id, ULONG max_id);

/** @brief 查找缓冲区中最新一条匹配 event_id 的记录并提取 4 个附加信息字段。
 *  @param buf 追踪缓冲区首地址。
 *  @param buf_size 缓冲区总字节数。
 *  @param event_id 目标事件 ID。
 *  @param out_i1 输出 info_field_1（允许 TX_NULL）。
 *  @param out_i2 输出 info_field_2（允许 TX_NULL）。
 *  @param out_i3 输出 info_field_3（允许 TX_NULL）。
 *  @param out_i4 输出 info_field_4（允许 TX_NULL）。
 *  @return TX_SUCCESS 表示找到；TX_NOT_DONE 表示未找到。
 */
UINT tracex_example_find_event_info(const UCHAR *buf, ULONG buf_size, ULONG event_id, ULONG *out_i1,
                                    ULONG *out_i2, ULONG *out_i3, ULONG *out_i4);

/** @brief 将 TX_TRACE_OBJECT_TYPE_* 转换为简明类型名称。
 *  @param obj_type 对象类型字节。
 *  @return 静态常量类型字符串。
 */
const char *tracex_example_object_type_str(UCHAR obj_type);

/** @brief 打印对象注册表中所有已登记的 ThreadX 对象（线程、队列、信号量、互斥量、定时器等）。
 *  @param tag 日志模块标签。
 *  @param buf 追踪缓冲区首地址。
 *  @param buf_size 缓冲区总字节数。
 */
void tracex_example_log_objects(const char *tag, const UCHAR *buf, ULONG buf_size);

/** @brief 打印缓冲区头部摘要、容量利用率、校验和以及 GDB 导出 .trx 命令。
 *  @param tag 日志模块标签。
 *  @param buf 追踪缓冲区首地址。
 *  @param buf_size 缓冲区总字节数。
 */
void tracex_example_log_summary(const char *tag, const UCHAR *buf, ULONG buf_size);

/** @brief 以十六进制帧形式导出 .trx 缓冲区数据（可指定预览长度或全量导出）。
 *  @param tag 日志模块标签。
 *  @param buf 追踪缓冲区首地址。
 *  @param buf_size 缓冲区总字节数。
 *  @param max_bytes 最多导出的字节数；传入 0 或 >= buf_size 时导出完整缓冲区。
 */
void tracex_example_dump_hex(const char *tag, const UCHAR *buf, ULONG buf_size, ULONG max_bytes);

#endif /* TRACEX_EXAMPLE_COMMON_H */
