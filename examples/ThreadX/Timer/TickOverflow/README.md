<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 32 位 Tick 溢出回绕安全比较算法示例说明。 -->

# ThreadX 32 位 Tick 溢出回绕处理（`ThreadX/Timer/TickOverflow`）

## 示例功能

在 1 kHz 系统节拍下，32 位无符号系统时钟 `tx_time_get()` 每运行约 49.71 天会从 `0xFFFFFFFF` 回绕至 `0x00000000`。本示例演示：

1. **反例对照**：为什么直接写 `deadline = start + timeout; if (now >= deadline)` 在临近 `0xFFFFFFFF` 时会立即误判超时。
2. **安全算法**：利用 C 语言无符号模运算 `(ULONG)(now - start) >= timeout`（封装为 `example_ticks_elapsed()` 与 `example_timeout_expired()`），只要超时时长小于 `2^31` 个 Tick，跨越回绕点依然完全准确。
3. **实时跨越实测**：通过 `tx_time_set()` 将逻辑时钟拨至 `0xFFFFFF88`（距溢出 120 ms），启动 250 ms 超时循环，实时跨越 `0xFFFFFFFF -> 0x00000000` 并校验经过时间与剩余时间。

## 主要 API

- `tx_time_set()`
- `tx_time_get()`
- `example_ticks_elapsed()`
- `example_timeout_expired()`
- `example_timeout_remaining()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（默认 `1000`）

## 硬件要求

无特殊外设要求，支持全部单核及双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-timer-wrap --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Timer/TickOverflow
cmake --build build/examples/tx-timer-wrap

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Timer/TickOverflow
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮可见 `now` 从 `0xFFFFFF88` 自然增长并回绕为 `0x000000xx`，`elapsed` 连续递增至 `>= 250`：
  `[4294967176][I][TX_WRAP] round=1 set start=0xFFFFFF88 (timeout=250 ticks)`
  `[00000130][I][TX_WRAP] round=1 done end=0x00000082 total_elapsed=250 ticks (wrap OK)`

## 注意事项

- `tx_time_set()` 仅修改 ThreadX 的自由运行逻辑时钟 `_tx_timer_system_clock`，不会干扰已激活的软件定时器、`tx_thread_sleep()` 或板级单调硬件计数 `wch_ticks`。
- 无符号差值法要求单次比较间隔严格小于 `0x80000000` Tick（1 kHz 下约 24.8 天），足以覆盖常规嵌入式超时场景。
