<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 字节内存池基础示例说明。 -->

# ThreadX 字节内存池基础分配与释放（`ThreadX/BytePool/Basic`）

## 示例功能

演示 `TX_BYTE_POOL` 类似堆的变长内存管理用法：静态创建 1024 字节内存池，每 500 ms 依次申请 32、96、200 字节三块不同尺寸内存，写入并校验隔离数据，随后全部释放并核对 `tx_byte_pool_info_get()` 返回的可用字节数恢复至初始值。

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
cmake -G Ninja -B build/examples/tx-byte-basic --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/BytePool/Basic
cmake --build build/examples/tx-byte-basic

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/BytePool/Basic
cmake --build --preset dual-release
```

## 预期运行结果

- 启动时打印初始可用字节数（1016 字节，含 8 字节尾哨兵开销）与初始碎片数（2）；
- 每 500 ms 打印分配后与释放后的剩余字节和碎片计数：
  `[00000000][I][TX_BYTE_BASIC] pool created: size=1024 avail=1016 frags=2`
  `[00000000][I][TX_BYTE_BASIC] round=1 used_avail=664(frags=5) -> freed_avail=1016(frags=5)`

## 注意事项

- `tx_byte_allocate()` 和 `tx_byte_release()` **不可在 ISR 中调用**，且分配时间随碎片数量变化，不具备 $O(1)$ 确定性。
- 适合在初始化阶段一次性分配线程栈或长生命周期缓冲；频繁的小块运行时动态分配应改用 `TX_BLOCK_POOL`。
