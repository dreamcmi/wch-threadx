<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 块内存池基础示例说明。 -->

# ThreadX 块内存池确定性分配与释放（`ThreadX/BlockPool/Basic`）

## 示例功能

演示 `TX_BLOCK_POOL` 固定大小对象的 $O(1)$ 确定性分配与释放：静态创建包含 6 个 64 字节块的内存池，每轮分配全部 6 块并统计总微秒耗时、验证满池返回 `TX_NO_MEMORY`，随后交错释放偶数块并立即重新申请 3 块以证明固定块池**完全不存在外部碎片**，最后全部归还并校验余量。

## 主要 API

- `tx_block_pool_create()`
- `tx_block_allocate()`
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
cmake -G Ninja -B build/examples/tx-blk-basic --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/BlockPool/Basic
cmake --build build/examples/tx-blk-basic

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/BlockPool/Basic
cmake --build --preset dual-release
```

## 预期运行结果

- 启动后校验 `total=6`，每 500 ms 打印一次批量分配微秒耗时与交错复用通过日志：
  `[00000000][I][TX_BLK_BASIC] block pool ready: block_size=64 total=6`
  `[00000000][I][TX_BLK_BASIC] round=1 alloc 6 blocks in 3 us, interleaved reuse OK (avail=6/6)`

## 注意事项

- 每个块在内存池内部前部自带 `sizeof(VOID *)` 指针头，因此容量计算公式必须是 `N * (aligned_block_size + sizeof(VOID *))`，漏算头部开销会导致实际切出的块数少于预期。
- `tx_block_allocate(..., TX_NO_WAIT)` 和 `tx_block_release()` 均可在 ISR 中安全调用（而 `TX_BYTE_POOL` 不可在 ISR 中使用）。
