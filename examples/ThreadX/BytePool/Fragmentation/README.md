<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 字节内存池外部碎片与合并恢复示例说明。 -->

# ThreadX 字节内存池外部碎片与合并恢复（`ThreadX/BytePool/Fragmentation`）

## 示例功能

直观复现实时系统中变长堆/字节池最经典的**外部碎片（External Fragmentation）**问题，并展示 ThreadX 惰性合并行为与为何实时任务更推荐固定块内存池（`TX_BLOCK_POOL`）：

1. 在 512 字节池中连续分配 8 个 52 字节小块；
2. 交错释放偶数号块（0、2、4、6）：此时总空闲字节高达 264 字节，却因被奇数号块隔开，申请 128 字节连续块必然返回 `TX_NO_MEMORY`；
3. 释放全部奇数号块：此时碎片数暂未减少（ThreadX 采用**搜索时惰性合并**策略）；
4. 申请 440 字节大块：内核在遍历过程中自动合并所有相邻空闲片段并成功分配，碎片数显著回落。

## 主要 API

- `tx_byte_pool_create()`
- `tx_byte_allocate()`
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
cmake -G Ninja -B build/examples/tx-byte-frag --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/BytePool/Fragmentation
cmake --build build/examples/tx-byte-frag

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/BytePool/Fragmentation
cmake --build --preset dual-release
```

## 预期运行结果

- 每 550 ms 输出一次外部碎片失败与释放后合并恢复对比日志：
  `[00000000][W][TX_BYTE_FRAG] round=1 FRAGMENTED: avail=264B frags=10, alloc 128B -> TX_NO_MEMORY/TX_START_ERROR`
  `[00000000][I][TX_BYTE_FRAG] round=1 COALESCED: avail=504B alloc 440B OK, frags 10 -> 3`

## 注意事项

- **为什么硬实时业务优先使用固定块内存池（`TX_BLOCK_POOL`）**：
  - `TX_BYTE_POOL` 的首次适应（First-Fit）搜索与合并耗时与碎片数量成正比，且交错分配/释放必然产生外部碎片；
  - `TX_BLOCK_POOL` 的分配与释放均为常数时间 $O(1)$ 链表头操作，永远不会产生外部碎片（参见 `BlockPool/Basic`）。
- 若必须使用 `TX_BYTE_POOL`，建议仅在系统启动期做一次性切分，避免在长期运行的主循环中反复申请释放不同尺寸的小块。
