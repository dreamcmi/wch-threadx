<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 队列到达回调通知示例说明。 -->

# ThreadX 队列发送通知回调与多队列复用（`ThreadX/Queue/ReceiveNotify`）

## 示例功能

演示 Eclipse ThreadX 特色的事件驱动回调机制 `tx_queue_send_notify()`：为控制命令队列（`g_cmd_queue`）与业务数据队列（`g_data_queue`）注册发送到达通知回调，回调中置位 `TX_EVENT_FLAGS_GROUP`，使单个高优先级分发线程同时监听多条队列并按优先级无轮询排空处理。

## 主要 API

- `tx_queue_create()`
- `tx_queue_send_notify()`
- `tx_queue_send()`
- `tx_queue_receive()`（`TX_NO_WAIT` 批量排空）
- `tx_event_flags_create()` / `tx_event_flags_set()` / `tx_event_flags_get()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）
- **不可定义** `TX_DISABLE_NOTIFY_CALLBACKS`（默认未定义，启用通知回调）

## 硬件要求

无特殊外设要求，建议 RAM ≥ 16 KiB 的单核目标或双核 CH32H417 目标（含 3 个应用线程）。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-q-notify --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Queue/ReceiveNotify
cmake --build build/examples/tx-q-notify

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Queue/ReceiveNotify
cmake --build --preset dual-release
```

## 预期运行结果

- 两条队列任意一条有消息入队时，回调立即唤醒分发线程并打印消息与回调命中计数：
  `[00000000][I][TX_Q_NOTIFY] CMD  msg=0xc0000001 notify_hits=1 total=1`
  `[00000000][I][TX_Q_NOTIFY] DATA msg=0xd0000001 notify_hits=1 total=2`
- `example_count` 随处理消息总数递增。

## 注意事项

- `tx_queue_send_notify()` 注册的回调函数在发送方上下文（含 ISR）中执行，因此回调内**绝对不能阻塞**，也不宜直接执行耗时逻辑或打印长日志。
- 事件标志位不计数：若分发线程运行前同一队列被连续写入多条消息，事件位仅置位一次，因此唤醒后必须使用 `while (tx_queue_receive(..., TX_NO_WAIT) == TX_SUCCESS)` 排空整条队列，避免漏消费。
