<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 字节内存池耗尽检测与降级释放示例说明。 -->

# ThreadX 字节内存池耗尽检测与安全降级（`ThreadX/BytePool/Exhaustion`）

## 示例功能

演示字节内存池资源耗尽时的防御式编程模式：在 512 字节池中循环以 `TX_NO_WAIT` 申请 64 字节块直到返回 `TX_NO_MEMORY`，记录最大可分配块数与剩余字节，随后触发降级策略主动回收一半缓存，验证关键业务缓冲能够重新成功申请，最后归还全部内存确保零泄漏。

## 主要 API

- `tx_byte_pool_create()`
- `tx_byte_allocate()`（`TX_NO_WAIT`，检测 `TX_NO_MEMORY`）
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
cmake -G Ninja -B build/examples/tx-byte-exh --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/BytePool/Exhaustion
cmake --build build/examples/tx-byte-exh

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/BytePool/Exhaustion
cmake --build --preset dual-release
```

## 预期运行结果

- 每次在 RV32 下成功分配 7 块 64 字节内存后命中 `TX_NO_MEMORY`，降级释放 3 块后关键分配成功并全部回收至 504 字节：
  `[00000000][W][TX_BYTE_EXH] round=1 exhausted at 7 chunks (TX_NO_MEMORY/TX_START_ERROR) rem_avail=0 frags=8`
  `[00000000][I][TX_BYTE_EXH] round=1 degraded release=3 -> critical alloc OK, restored=504`

## 注意事项

- 切勿忽略 `tx_byte_allocate()` 的返回值；失败时输出指针可能未被修改，应始终初始化为 `TX_NULL` 并仅在返回 `TX_SUCCESS` 后解引用。
- 释放指针后应立即置为 `TX_NULL`，防止错误恢复路径触发二次释放（`tx_byte_release()` 会返回 `TX_PTR_ERROR`）。
