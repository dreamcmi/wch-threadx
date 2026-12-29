<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 块内存池与消息队列联合使用示例说明。 -->

# ThreadX 块内存池与消息队列联合传递（`ThreadX/BlockPool/WithQueue`）

## 示例功能

演示 `TX_BLOCK_POOL` 与 `TX_QUEUE` 配合传递 64 字节定长消息块的完整工程范式，并重点展示**异常路径防内存泄漏回滚**：

- 块池提供 5 个 64 字节定长块，队列深度刻意设为 3；
- 生产者每轮突发申请 4 块并以 `TX_NO_WAIT` 投递指针：前 3 块成功入队并移交所有权，第 4 块遭遇 `TX_QUEUE_FULL` 时立即调用 `tx_block_release()` 回滚释放；
- 消费者排空并释放 3 个正常消息块后，断言 `available_blocks == 5/5`，验证正常与异常路径均零泄漏。

## 主要 API

- `tx_block_pool_create()` / `tx_block_allocate()` / `tx_block_release()`
- `tx_block_pool_info_get()`
- `tx_queue_create()` / `tx_queue_send()` / `tx_queue_receive()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）

## 硬件要求

无特殊外设要求，建议 RAM ≥ 8 KiB 的单核目标或双核 CH32H417 目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-blk-queue --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/BlockPool/WithQueue
cmake --build build/examples/tx-blk-queue

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/BlockPool/WithQueue
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮日志打印 1 次队列满回滚释放与 3 条正常消费，且池余量始终恢复 `5/5`：
  `[00000000][W][TX_BLK_QUEUE] queue full on id=4 -> rolled back & released (drops=1)`
  `[00000080][I][TX_BLK_QUEUE] round=1 consumed=3 rollbacks=1 pool_avail=5/5 (no leak)`

## 注意事项

- 任何“先 `tx_block_allocate()` 再 `tx_queue_send()`”的组合都必须严格处理发送失败分支：只要 `tx_queue_send()` 返回非 `TX_SUCCESS`（包括 `TX_QUEUE_FULL`、`TX_WAIT_ABORTED` 等），生产者必须立刻释放该块，否则数次异常后整个块池会被彻底耗尽。
- 同样，若后续需要对队列执行清空或关闭，切忌直接调用 `tx_queue_flush()`，应先逐条 `tx_queue_receive(..., TX_NO_WAIT)` 并调用 `tx_block_release()` 归还所有在途内存块。
