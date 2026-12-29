<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 互斥量死锁风险演示与避免示例说明。 -->

# ThreadX 互斥量死锁风险演示与避免（`ThreadX/Mutex/DeadlockAvoidance`）

## 示例功能

分两阶段对比演示多锁死锁的成因与根治手段：
1. **阶段 1（交叉加锁 + 超时回退）**：`task_a` 按 `mutex_a -> mutex_b`、`task_b` 按 `mutex_b -> mutex_a` 反向获取双锁形成循环等待，利用 100 ms 有限超时捕获 `TX_NOT_AVAILABLE` 并立即释放第一把锁安全退让，核验双锁均无泄漏；
2. **阶段 2（固定全局锁序）**：两线程严格统一按 `mutex_a -> mutex_b` 顺序加锁、`mutex_b -> mutex_a` 逆序解锁，即使使用 `TX_WAIT_FOREVER` 也彻底消除死锁。

## 主要 API

- `tx_mutex_create()`
- `tx_mutex_get()`（有限超时与 `TX_WAIT_FOREVER`）
- `tx_mutex_put()`
- `tx_mutex_info_get()`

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
cmake -G Ninja -B build/examples/tx-mtx-dlk --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Mutex/DeadlockAvoidance
cmake --build build/examples/tx-mtx-dlk

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Mutex/DeadlockAvoidance
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮同时报告阶段 1 超时安全回退次数与阶段 2 固定锁序无冲突完成次数：
  `[00000220][I][TX_MTX_DLK] round=1 P1(cross_backoff=1 rec=1) P2(ordered_ok=2)`
- `example_count` 每轮递增 1。

## 注意事项

- 消除多锁死锁的根本原则是**全局统一加锁顺序**（如按锁地址或模块层级编号从小到大加锁），而不是仅依赖超时重试；超时回退主要作为防御性兜底与故障诊断手段。
- 尽量减少同时持有两把及以上互斥量的设计；若两块数据总需一起修改，应合并为同一把锁保护。
