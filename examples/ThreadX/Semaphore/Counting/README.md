<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 计数信号量示例说明。 -->

# ThreadX 计数信号量（`ThreadX/Semaphore/Counting`）

## 示例功能

演示计数信号量累计多次事件的能力：高优先级生产者每 500 ms 连续调用 4 次 `tx_semaphore_put()` 模拟突发到达的 4 个事件，中优先级消费者通过 `tx_semaphore_get()` 逐条消费（每条模拟 40 ms 处理耗时），并通过 `tx_semaphore_info_get()` 观察剩余待消费计数从 3/4 递减至 0。

## 主要 API

- `tx_semaphore_create()`
- `tx_semaphore_put()`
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
cmake -G Ninja -B build/examples/tx-sem-cnt --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Semaphore/Counting
cmake --build build/examples/tx-sem-cnt

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Semaphore/Counting
cmake --build --preset dual-release
```

## 预期运行结果

- 每 500 ms 生产者突发释放 4 个计数，消费者依次消费完 4 条事件且不丢失任何一次触发：
  `[00000000][I][TX_SEM_CNT] burst=1 produced=+4 direct_wake=0 queued=4 total=4`
  `[00000000][I][TX_SEM_CNT] consumed=1 remaining=3`
  `[00000040][I][TX_SEM_CNT] consumed=2 remaining=2`
  `[00000080][I][TX_SEM_CNT] consumed=3 remaining=1`
  `[00000120][I][TX_SEM_CNT] consumed=4 remaining=0`
- `example_count` 随消费条数持续递增。

## 注意事项

- ThreadX 计数信号量内部计数为 32 位 `ULONG`；若生产速率长期大于消费速率，计数会持续增长（极端情况下回绕为 0），必要时可用 `tx_semaphore_ceiling_put()` 设置合理上限。
- 若消费端已阻塞在信号量上，首次 `tx_semaphore_put()` 会直接将该事件转交并唤醒消费线程，因此队列剩余计数值为 `burst - 1`。
