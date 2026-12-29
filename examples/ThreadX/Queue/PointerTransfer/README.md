<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 队列传递静态缓冲区指针示例说明。 -->

# ThreadX 队列传递指针与所有权回收（`ThreadX/Queue/PointerTransfer`）

## 示例功能

演示如何用 `TX_1_ULONG` 队列传递大型静态缓冲区的指针，并通过“空闲队列（`g_free_queue`）+ 工作队列（`g_work_queue`）”闭环明确管理缓冲区所有权的借出、移交与回收，彻底避免大结构体整块拷贝以及并发读写冲突。

## 主要 API

- `tx_queue_create()`（`TX_1_ULONG`）
- `tx_queue_send()`
- `tx_queue_receive()`
- `tx_queue_info_get()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）

## 硬件要求

无特殊外设要求，建议 RAM ≥ 8 KiB 的单核目标或双核 CH32H417 目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-q-ptr --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Queue/PointerTransfer
cmake --build build/examples/tx-q-ptr

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Queue/PointerTransfer
cmake --build --preset dual-release
```

## 预期运行结果

- 消费者每 350 ms 收到一个静态缓冲区地址，校验 64 字节载荷并归还空闲队列：
  `[00000000][I][TX_Q_PTR] handled pkt=0x2000... seq=1 len=64 free_bufs=4`
- 4 块缓冲区循环复用，无泄漏、无数据竞争。

## 注意事项

- 常见坑点：调用 `tx_queue_send(&q, &pkt, ...)` 和 `tx_queue_receive(&q, &pkt, ...)` 时必须传入指针变量的地址（`&pkt`），若误传 `pkt` 会把缓冲区前 4 字节内容而非指针本身拷贝进队列。
- 绝对不要把线程栈上的局部变量地址通过队列传给另一线程；指针发出后发送方应立即置 `NULL`，不得再访问该缓冲区。
