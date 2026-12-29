<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 块内存池阻塞等待与超时处理示例说明。 -->

# ThreadX 块内存池阻塞等待与超时处理（`ThreadX/BlockPool/WaitTimeout`）

## 示例功能

演示固定块内存池（`TX_BLOCK_POOL`）在全部内存块被占满时的超时与阻塞等待行为：持有者线程先占满仅有的 2 个块并保持 250 ms；申请者线程首次带 100 ms 超时申请并验证返回 `TX_NO_MEMORY`，随后以 400 ms 超时挂起等待，待持有者调用 `tx_block_release()` 时内核直接将归还的块转交给申请者并立即唤醒。

## 主要 API

- `tx_block_pool_create()`
- `tx_block_allocate()`（有限 Tick 超时 / 阻塞唤醒）
- `tx_block_release()`
- `tx_block_pool_info_get()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）

## 硬件要求

无特殊外设要求，建议 RAM ≥ 8 KiB 的单核目标或双核 CH32H417 目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-blk-wait --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/BlockPool/WaitTimeout
cmake --build build/examples/tx-blk-wait

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/BlockPool/WaitTimeout
cmake --build --preset dual-release
```

## 预期运行结果

- 申请者先在约 100 ms 处报告 `TX_NO_MEMORY`，随后在持有者第 250 ms 释放 `blk0` 后立即收到同一地址并唤醒：
  `[00000100][W][TX_BLK_WAIT] round=1 allocate timed out (TX_NO_MEMORY/TX_START_ERROR) after 100 ms`
  `[00000250][I][TX_BLK_WAIT] round=1 holder releasing blk0=0x2000... (suspended=1)`
  `[00000250][I][TX_BLK_WAIT] round=1 requester woke with blk=0x2000... in 150 ms (avail=2)`

## 注意事项

- 在线程上下文中可以使用有限超时或 `TX_WAIT_FOREVER` 实现自然背压；在 ISR 上下文中调用 `tx_block_allocate()` 时只能传入 `TX_NO_WAIT`。
- 相比字节内存池，固定块池的释放唤醒过程也是严格 $O(1)$ 的，因为每个块大小完全一致，无需搜索或合并碎片。
