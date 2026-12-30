/**
 * SPDX-License-Identifier: Apache-2.0
 * @file bench_config.h
 * @brief CDC ACM 和 WinUSB 吞吐测试共用的设备端配置。修改后重新构建并烧录。
 */
#ifndef USBX_BENCH_CONFIG_H
#define USBX_BENCH_CONFIG_H

#include "ux_example_common.h"

/** @brief 每块数据缓冲的字节数。收发线程交替使用两块，长度须为整包的倍数。 */
#define BENCH_BLOCK_BYTES (180u * 1024u)

/** @brief USBX 协议栈的内存池大小，单位为字节。两块数据缓冲单独分配。 */
#define BENCH_USBX_POOL_BYTES (12u * 1024u)

/** @brief 设备接受的单轮数据量上限，单位为 MiB。实际长度由上位机指定。 */
#define BENCH_MAX_MIB 64u

/** @brief 每次 USBX 收发的超时节拍数。空闲时等待下一轮命令不受此限制。 */
#define BENCH_IO_TIMEOUT_TICKS (3u * TX_TIMER_TICKS_PER_SECOND)

/** @brief OUT 整包后检测空闲的间隔，单位为微秒。定长测速使用 0，关闭空闲检测。 */
#define BENCH_RX_GAP_US 0u

/** @brief 生产线程的栈大小，单位为字节。负责初始化、收命令、接收或生成数据。 */
#define BENCH_PRODUCER_STACK_BYTES 3072u

/** @brief 消费线程的栈大小，单位为字节。负责数据校验和发送。 */
#define BENCH_CONSUMER_STACK_BYTES 3072u

/** @brief 两个工作线程使用同一优先级，便于填完一块后主动让出处理器给发送线程。 */
#define BENCH_THREAD_PRIORITY 5u

/* OUT 请求容量必须覆盖完整的 USB 包，避免块末短包提前终止定长传输。 */
_Static_assert(BENCH_BLOCK_BYTES > 0 && BENCH_BLOCK_BYTES % UX_EX_BULK_MPS == 0,
               "BENCH_BLOCK_BYTES must be a positive multiple of the bulk packet size");
_Static_assert(BENCH_USBX_POOL_BYTES > 0, "BENCH_USBX_POOL_BYTES must be positive");
_Static_assert(BENCH_MAX_MIB >= 1 && BENCH_MAX_MIB <= 64, "BENCH_MAX_MIB must be 1..64");
_Static_assert(BENCH_IO_TIMEOUT_TICKS > 0 && BENCH_IO_TIMEOUT_TICKS < UX_WAIT_FOREVER,
               "BENCH_IO_TIMEOUT_TICKS must be positive and finite");
_Static_assert(BENCH_RX_GAP_US == 0 || (BENCH_RX_GAP_US >= 2 && BENCH_RX_GAP_US <= 65536),
               "BENCH_RX_GAP_US must be 0 or 2..65536");
_Static_assert(BENCH_PRODUCER_STACK_BYTES >= TX_MINIMUM_STACK &&
                   BENCH_PRODUCER_STACK_BYTES % 16u == 0,
               "BENCH_PRODUCER_STACK_BYTES must meet TX_MINIMUM_STACK and be a multiple of 16");
_Static_assert(BENCH_CONSUMER_STACK_BYTES >= TX_MINIMUM_STACK &&
                   BENCH_CONSUMER_STACK_BYTES % 16u == 0,
               "BENCH_CONSUMER_STACK_BYTES must meet TX_MINIMUM_STACK and be a multiple of 16");
/* 保持控制线程优先级较高。两个工作线程提交请求时仍用控制线程的优先级作抢占阈值。 */
_Static_assert(BENCH_THREAD_PRIORITY > UX_EX_CTRL_PRIORITY &&
                   BENCH_THREAD_PRIORITY < TX_MAX_PRIORITIES,
               "BENCH_THREAD_PRIORITY must be above UX_EX_CTRL_PRIORITY numerically and below "
               "TX_MAX_PRIORITIES");

#endif /* USBX_BENCH_CONFIG_H */
