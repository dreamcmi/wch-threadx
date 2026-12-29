<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 优先级继承消除反转示例说明。 -->

# ThreadX 优先级继承消除反转（`ThreadX/Scheduler/PriorityInheritance`）

## 示例功能

采用与 [PriorityInversion](../PriorityInversion/README.md) 相同的三线程（高 `6` / 中 `10` / 低 `14`）拓扑，仅将共享互斥锁的选项由 `TX_NO_INHERIT` 改为 `TX_INHERIT`。当高优先级线程阻塞在互斥锁上时，内核即时将持锁的低优先级线程有效优先级临时提升至 `6`，阻断中优先级线程（`10`）插队，从而将高优先级线程的等待时长从 ~100 ms 降至 ~20 ms。

## 主要 API

- `tx_mutex_create()`（使用 `TX_INHERIT`）
- `tx_mutex_get()` / `tx_mutex_put()`
- `tx_semaphore_create()` / `tx_semaphore_get()` / `tx_semaphore_put()`
- `tx_time_get()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）
- `TX_ENABLE_STACK_CHECKING`（可选，本仓默认开启）

## 硬件要求

无特殊外设要求，支持全部单核及双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-prio-inh --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Scheduler/PriorityInheritance
cmake --build build/examples/tx-prio-inh

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Scheduler/PriorityInheritance
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮验证低优先级线程有效优先级已提升为 `6`（`low_eff_prio=6`），中优先级未干扰（`med_hit=0`），高优先级等待仅约 `20ms`：
  `[00000020][I][TX_PRIO_INH] round=1 PROTECTED! high_wait=20ms low_eff_prio=6 med_hit=0`
- `example_count` 每轮递增 1。

## 注意事项

- 优先级继承可消除**无界优先级反转**，但仍无法消除低优先级线程临界区本身所需的有限时间（本例为 20 ms），因此持锁临界区仍应尽量短小。
- 一旦低优先级线程调用 `tx_mutex_put()` 释放最后一个触发继承的互斥锁，其有效优先级会立即自动回落到原始用户优先级 `14`。
