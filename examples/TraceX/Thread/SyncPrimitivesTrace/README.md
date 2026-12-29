<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief TraceX 同步原语综合事件追踪示例说明。 -->

# TraceX 同步原语综合追踪（`TraceX/Thread/SyncPrimitivesTrace`）

## 示例功能

在同一条生产者-消费者流水线中综合串联互斥量（`TX_MUTEX`）、消息队列（`TX_QUEUE`）与信号量（`TX_SEMAPHORE`），完整捕获三类同步原语交互时的阻塞、唤醒和对象归属事件：

- `prod_t` 获取互斥量更新共享累计值，发送结构化消息至 `item_q`，再释放信号量 `it_ready`。
- 高优先级 `cons_t` 被 `it_ready` 立即唤醒抢占，取出消息并在互斥量保护下读取统计值后插入用户事件 `4146`。
- 协调线程 `trx_ctrl` 在每批 4 条交互完成后停用追踪并汇总三类原语的事件条数。

## 主要 API

- `tx_trace_enable()` / `tx_trace_disable()`
- `tx_mutex_get()` / `tx_mutex_put()`
- `tx_queue_send()` / `tx_queue_receive()`
- `tx_semaphore_put()` / `tx_semaphore_get()`

## 依赖组件

- ThreadX（开启 `TX_ENABLE_EVENT_TRACE`）

## 必要配置宏

- `TX_ENABLE_EVENT_TRACE`（自动启用）

## 硬件要求

建议 RAM `>= 16 KiB` 的单核或双核目标。RAM 不超过 16 KiB 时分配 2560 B，其他目标使用 4096 B。16 KiB 目标扣除头部和 12 项对象表后可存 60 条记录，给一批约 50 条记录和期间出现的节拍中断留出空间。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/trx-sync --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=TraceX/Thread/SyncPrimitivesTrace
cmake --build build/examples/trx-sync

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=TraceX/Thread/SyncPrimitivesTrace
cmake --build --preset dual-release
```

## 预期运行结果

- 每批验证 4 条消息的序号、数值和 4 条对应打点，要求 16 次互斥量操作、8 次队列操作以及至少 10 次信号量操作。首次批次还包含工作线程进入初始等待产生的信号量操作，数量可能更多。
  `[00000005][I][TRX_SYNC] round=1 events(sem=10 mutex=16 queue=8) total_items=4`
- 在 PC 端 TraceX 中打开导出的 `.trx`，选中任意 `MG`/`MP`/`QS`/`QR`/`SP`/`SG` 图标即可在底部详情栏查看关联对象名称（`sh_mtx`、`item_q`、`it_ready`）和信息字段。

## 注意事项

- 同步原语和线程须在 `tx_trace_enable()` 前或启用期间创建，并确保 `registry_entries`（本例默认 `16`）足够登记所有对象，否则超出部分在 PC 端 TraceX 中只显示十六进制对象地址而无名称。
