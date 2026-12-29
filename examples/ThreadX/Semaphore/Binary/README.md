<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 二值信号量示例说明。 -->

# ThreadX 二值信号量（`ThreadX/Semaphore/Binary`）

## 示例功能

演示在 Eclipse ThreadX 中构造严格二值（0/1）信号量的标准做法：使用初值为 `0` 的 `TX_SEMAPHORE`，配合 `tx_semaphore_ceiling_put(&g_bin_sem, 1u)` 限制最大计数值为 `1`。生产者每轮连续触发 3 次释放，第 1 次成功将计数置 `1`，第 2、3 次返回 `TX_CEILING_EXCEEDED` 且计数保持为 `1`，消费者最终仅被唤醒并消费 1 次。

## 主要 API

- `tx_semaphore_create()`
- `tx_semaphore_ceiling_put()`
- `tx_semaphore_get()`
- `tx_semaphore_info_get()`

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
cmake -G Ninja -B build/examples/tx-sem-bin --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Semaphore/Binary
cmake --build build/examples/tx-sem-bin

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Semaphore/Binary
cmake --build --preset dual-release
```

## 预期运行结果

- 每 400 ms 输出一次突发钳位与单次消费记录：
  `[00000000][I][TX_SEM_BIN] burst=1 puts=3 ok=1 clamped=2 sem_val=1`
  `[00000000][I][TX_SEM_BIN] consumed=1 sem_val=0 total_clamped=2`
- `example_count` 每轮递增 1。

## 注意事项

- 二值信号量适合“有/无事件”的轻量级通知；若需保护共享资源防止优先级反转，应使用支持所有权和优先级继承的 `TX_MUTEX`。
- 若调用 `tx_semaphore_ceiling_put()` 时已有线程挂起在该信号量上，内核会先直接唤醒一个等待线程而不递增计数，因此计数上限检查仅在无挂起线程时生效。
