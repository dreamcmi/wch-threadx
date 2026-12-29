<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 真实硬件中断唤醒事件标志示例说明。 -->

# ThreadX 真实硬件 ISR 唤醒事件标志（`ThreadX/EventFlags/IsrNotify`）

## 示例功能

演示经典的“中断顶半部 + 线程底半部”实时协作模型：通过平台抽象接口 `example_platform_irq_register()` / `example_platform_irq_trigger()` 触发 WCH 青稞处理器真实的硬件软件中断（PFIC SWI，中断号 14）；ISR 经 `WCH_THREADX_IRQ` 统一汇编入口进入后仅调用 ISR 安全的 `tx_event_flags_set(..., TX_OR)`，立即抢占并唤醒高优先级处理线程，同时测算硬件中断到线程恢复运行的微秒级延迟。

## 主要 API

- `tx_event_flags_create()`
- `tx_event_flags_set()`（ISR 内仅使用 `TX_OR`）
- `tx_event_flags_get()`（`TX_OR_CLEAR`）
- `example_platform_irq_register()` / `example_platform_irq_trigger()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）
- `WCH_EXAMPLE_SWI`（选择 `ThreadX/EventFlags/IsrNotify` 时由 `cmake/examples.cmake` 自动启用并链接 `example_swi_vector.S`）

## 硬件要求

需要支持 PFIC 软件中断（IRQ 14）的 WCH 青稞目标（全系单核及双核 CH32H417 均支持），建议 RAM ≥ 8 KiB。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-ef-isr --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/EventFlags/IsrNotify
cmake --build build/examples/tx-ef-isr

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/EventFlags/IsrNotify
cmake --build --preset dual-release
```

## 预期运行结果

- 每 350 ms 触发一次真实 PFIC 软中断，底半部线程立即唤醒并打印次数与微秒级延迟：
  `[00000350][I][TX_EF_ISR] SWI handled=1 isr_cnt=1 wakeup_latency=4 us`
- `example_count` 随中断处理次数递增。

## 注意事项

- 在青稞端口上，凡是在 ISR 中调用 ThreadX API 的中断都必须经 `WCH_THREADX_IRQ` 统一汇编入口进入，不得叠加 GCC `interrupt` 属性。
- ISR 回调函数中只能调用允许在中断上下文执行的非阻塞 ThreadX API（如 `tx_event_flags_set(..., TX_OR)`），绝不可调用 `tx_event_flags_get()`、互斥锁或串口长日志打印。
