<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 队列按值传递结构体示例说明。 -->

# ThreadX 队列按值传递结构体（`ThreadX/Queue/StructTransfer`）

## 示例功能

演示如何通过 `TX_QUEUE` 按值拷贝传递固定大小结构体（`sensor_frame_t`，16 字节 = `TX_4_ULONG`）。在编译期使用 C11 `_Static_assert` 校验结构体大小是 `ULONG` 的整数倍且不超过 `TX_16_ULONG`；发送方在入队后立即清空栈上副本，接收方对收到的独立拷贝进行校验和与序号验证。

## 主要 API

- `tx_queue_create()`（`TX_4_ULONG` 消息宽度）
- `tx_queue_send()`
- `tx_queue_receive()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）
- `TX_QUEUE_MESSAGE_MAX_SIZE`（默认 `TX_16_ULONG`，即单条消息最大 64 字节）

## 硬件要求

无特殊外设要求，建议 RAM ≥ 8 KiB 的单核目标或双核 CH32H417 目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-q-struct --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Queue/StructTransfer
cmake --build build/examples/tx-q-struct

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Queue/StructTransfer
cmake --build --preset dual-release
```

## 预期运行结果

- 每 400 ms 输出一条通过校验的采样帧日志：
  `[00000000][I][TX_Q_STRUCT] frame seq=1 tick=0 temp=25.15C crc=0x...`
- `example_count` 随帧序号递增。

## 注意事项

- 若结构体字节数不是 `sizeof(ULONG)` 的整数倍，按 `ULONG` 拷贝会越界读取相邻内存，因此必须通过填充字段与 `_Static_assert` 保证对齐。
- 若结构体大于 64 字节（`TX_16_ULONG`），不应直接按值入队，请改用指针传递（`Queue/PointerTransfer`）或块池零拷贝（`Queue/ZeroCopy`）。
