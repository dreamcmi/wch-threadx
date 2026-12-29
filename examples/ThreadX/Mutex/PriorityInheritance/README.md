<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 互斥量优先级继承与动态优先级核验示例说明。 -->

# ThreadX 互斥量优先级继承动态验证（`ThreadX/Mutex/PriorityInheritance`）

## 示例功能

从互斥量状态观测角度精确定量验证 `TX_INHERIT` 优先级继承机制：最高优先级观测线程（`4`）在低优先级线程（`14`）持锁前、高优先级线程（`6`）阻塞竞争该锁期间以及解锁释放后三个时间点，分别调用 `tx_thread_info_get()` 与 `tx_mutex_info_get()` 并核验有效优先级字段 `tx_thread_priority`，完整观察 `14 -> 6 -> 14` 的动态变化。

## 主要 API

- `tx_mutex_create()`（使用 `TX_INHERIT`）
- `tx_mutex_get()` / `tx_mutex_put()`
- `tx_mutex_info_get()`
- `tx_thread_info_get()`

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
cmake -G Ninja -B build/examples/tx-mtx-inh --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Mutex/PriorityInheritance
cmake --build build/examples/tx-mtx-inh

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Mutex/PriorityInheritance
cmake --build --preset dual-release
```

## 预期运行结果

- 每 400 ms 输出三阶段优先级核验记录，可见基础用户优先级保持 `14`，有效运行时优先级由 `14` 临时提升至 `6` 并在解锁后恢复 `14`：
  `[00000060][I][TX_MTX_INH] round=1 base=14 eff: before=14 -> during=6 -> after=14 susp=1`
- `example_count` 每轮递增 1。

## 注意事项

- **重要差异**：ThreadX 的 `tx_thread_info_get()` 返回的 `priority` 是线程配置的**用户基础优先级**（`tx_thread_user_priority`），在优先级继承期间保持不变；真正参与调度器比较的运行时有效优先级保存在 `TX_THREAD` 控制块的 `tx_thread_priority` 字段中。
- 若多个更高优先级线程同时等待同一 `TX_INHERIT` 互斥量，持有者会继承等待队列中的最高优先级。
