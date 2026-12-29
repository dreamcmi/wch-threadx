<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 多线程汇合屏障与阶段广播同步示例说明。 -->

# ThreadX 多线程汇合屏障与阶段广播同步（`ThreadX/EventFlags/MultiThreadSync`）

## 示例功能

演示如何仅用一个 `TX_EVENT_FLAGS_GROUP` 实现多轮无竞态的**多线程汇合屏障（Rendezvous Barrier）**与**阶段广播同步**：

1. 3 个工作线程以不同耗时（60 / 120 / 180 ms）完成阶段 A 后分别置位签到比特，并等待 `EVT_STAGE_GO`；
2. 协调线程通过 `TX_AND_CLEAR` 收齐全部 3 个签到后广播 `EVT_STAGE_GO`（`TX_OR` 保留模式），同时唤醒全部工作线程执行阶段 B；
3. 待全部工作线程完成阶段 B 并置位完成比特后，协调线程安全清零 `EVT_STAGE_GO`，再广播 `EVT_ROUND_NEXT` 开启下一轮。

## 主要 API

- `tx_event_flags_create()`
- `tx_event_flags_set()`（`TX_OR` 签到/广播、`TX_AND` 安全清除）
- `tx_event_flags_get()`（`TX_AND_CLEAR` 汇合、`TX_OR` 广播接收）

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）

## 硬件要求

无特殊外设要求，建议 RAM ≥ 16 KiB 的单核目标或双核 CH32H417 目标（含 4 个应用线程）。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-ef-sync --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/EventFlags/MultiThreadSync
cmake --build build/examples/tx-ef-sync

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/EventFlags/MultiThreadSync
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮在最慢线程到达（约 180 ms）处汇合放行，再经 40 ms 同步完成阶段 B，3 个工作线程轮次完全对齐：
  `[00000220][I][TX_EF_SYNC] round=1 barrier=180 ms total=220 ms workers=(1,1,1)`
- `example_count` 随同步轮次递增。

## 注意事项

- 循环屏障的经典坑点是“广播位过早清零”：若协调者置位 `EVT_STAGE_GO` 后立即清零，低优先级工作线程可能错过唤醒。本例通过两阶段握手（收齐全部 `EVT_FINISHED` 后才清 `EVT_STAGE_GO`，收齐全部 `EVT_ARRIVED` 后才清 `EVT_ROUND_NEXT`）在任意优先级组合下均无竞态。
- 广播等待方必须使用不清除的 `TX_OR`，而汇聚方使用 `TX_AND_CLEAR`。
