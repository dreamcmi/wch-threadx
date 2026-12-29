<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 字节内存池阻塞等待与超时恢复示例说明。 -->

# ThreadX 字节内存池阻塞等待与超时恢复（`ThreadX/BytePool/WaitTimeout`）

## 示例功能

演示 `tx_byte_allocate()` 支持超时与阻塞挂起的同步能力：持有者线程先占用 384 字节池中的 280 字节并保持 250 ms；申请者线程首次以 100 ms 超时申请 200 字节并捕获 `TX_NO_MEMORY`，随后以 400 ms 超时阻塞挂起，待持有者调用 `tx_byte_release()` 后由内核自动唤醒并分配成功。

## 主要 API

- `tx_byte_pool_create()`
- `tx_byte_allocate()`（有限 Tick 超时 / 阻塞唤醒）
- `tx_byte_release()`
- `tx_byte_pool_info_get()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）

## 硬件要求

无特殊外设要求，建议 RAM ≥ 8 KiB 的单核目标或双核 CH32H417 目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-byte-wait --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/BytePool/WaitTimeout
cmake --build build/examples/tx-byte-wait

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/BytePool/WaitTimeout
cmake --build --preset dual-release
```

## 预期运行结果

- 申请者先在约 100 ms 处报告 `TX_NO_MEMORY` 超时，再在持有者第 250 ms 释放后立即被唤醒：
  `[00000100][W][TX_BYTE_WAIT] round=1 alloc 200B timed out (TX_NO_MEMORY/TX_START_ERROR) after 100 ms`
  `[00000250][I][TX_BYTE_WAIT] round=1 holder releasing 280 bytes (suspended=1)`
  `[00000250][I][TX_BYTE_WAIT] round=1 requester woke & allocated 200B in 150 ms`

## 注意事项

- 当多个线程同时挂起在同一个 `TX_BYTE_POOL` 上时，`tx_byte_release()` 仅按 FIFO（或经 `tx_byte_pool_prioritize()` 调整后的顺序）检查队头等待线程；若队头请求大块无法满足，后面的小块请求也不会被提前唤醒。
- 生产环境建议始终为 `tx_byte_allocate()` 设置合理超时，防止池碎片或内存泄漏导致线程永久死等。
