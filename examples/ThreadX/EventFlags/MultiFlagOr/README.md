<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 多事件位 OR 组合等待示例说明。 -->

# ThreadX 多事件位 OR 组合等待（`ThreadX/EventFlags/MultiFlagOr`）

## 示例功能

演示 `tx_event_flags_get()` 的 `TX_OR` 任一条件唤醒语义：两个事件源线程分别周期置位 `EVT_RX_FRAME`、`EVT_KEY_PRESS` 和 `EVT_ALARM`；单个高优先级处理线程通过 `TX_OR` 同时监听这 3 个标志位，任一事件到达即立即唤醒，逐位分发并累计各事件源计数。

## 主要 API

- `tx_event_flags_create()`
- `tx_event_flags_set()`（`TX_OR` / `TX_AND`）
- `tx_event_flags_get()`（`TX_OR`）

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）

## 硬件要求

无特殊外设要求，建议 RAM ≥ 16 KiB 的单核目标或双核 CH32H417 目标（含 3 个应用线程）。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-ef-or --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/EventFlags/MultiFlagOr
cmake --build build/examples/tx-ef-or

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/EventFlags/MultiFlagOr
cmake --build --preset dual-release
```

## 预期运行结果

- 任一事件源触发时处理线程立即输出命中掩码与分类统计：
  `[00000280][I][TX_EF_OR] matched=0x01 -> rx=1 key=0 alarm=0 total=1`
  `[00000430][I][TX_EF_OR] matched=0x02 -> rx=1 key=1 alarm=0 total=2`
  `[00000560][I][TX_EF_OR] matched=0x01 -> rx=2 key=1 alarm=0 total=3`

## 注意事项

- 在多事件 `TX_OR` 处理中应使用并列的 `if` 而非 `else if`，防止同一唤醒周期内多个位同时置位时漏处理其余位。
- 在生产代码中若事件源来自中断或高优先级线程，推荐用 `TX_OR_CLEAR` 代替 `TX_OR` + 手动 `TX_AND` 清零，以消除读-清之间的竞争窗口（详见 `EventFlags/AutoClear`）。
