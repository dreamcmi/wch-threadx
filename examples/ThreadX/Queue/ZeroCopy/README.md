<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 零拷贝数据传递示例说明。 -->

# ThreadX 块池 + 队列零拷贝数据传递（`ThreadX/Queue/ZeroCopy`）

## 示例功能

演示嵌入式高速数据通道的标准零拷贝架构：生产者从固定块内存池（`TX_BLOCK_POOL`）以 $O(1)$ 复杂度申请 128 字节大帧，填充数据后仅将 4 字节指针写入 `TX_QUEUE`；消费者收到指针后原地校验并处理数据，最后调用 `tx_block_release()` 将内存块归还块池。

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
cmake -G Ninja -B build/examples/tx-q-zcopy --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Queue/ZeroCopy
cmake --build build/examples/tx-q-zcopy

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Queue/ZeroCopy
cmake --build --preset dual-release
```

## 预期运行结果

- 每 300 ms 输出一次零拷贝帧处理日志，可见块地址复现且 `pool_avail` 释放后由 `3 -> 4` 恢复：
  `[00000000][I][TX_Q_ZCOPY] zero-copy frame=1 ptr=0x2000... crc=0x... pool_avail=3->4`
- `example_count` 随帧号递增，长期运行零泄漏。

## 注意事项

- 块池内存总大小必须计入每个块头部的 `sizeof(VOID *)` 元数据开销，即 `N * (block_size + sizeof(VOID *))`。
- 遵循单一所有权约定：入队成功则所有权移交给消费者；若 `tx_queue_send()` 返回错误（例如非阻塞队列满或超时），生产者必须在错误处理分支立刻调用 `tx_block_release()` 防止内存块泄漏。
