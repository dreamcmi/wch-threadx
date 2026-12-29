<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 中断与线程综合交互示例说明。 -->

# ThreadX 中断与线程综合交互（`ThreadX/Interrupt/IsrInteraction`）

## 示例功能

演示真实硬件中断（WCH 青稞 PFIC IRQ 14 软中断，经 `WCH_THREADX_IRQ` 统一汇编入口进入）与高优先级线程协作的典型顶半部/底半部架构：

1. 低优先级触发线程每 150 ms 写入模拟外设采样值，并调用 `example_platform_irq_trigger()` 触发硬件软中断。
2. 软中断回调（顶半部）以非阻塞方式把样本投入 `TX_QUEUE`（`TX_NO_WAIT`），并按阈值设置 `EVT_SAMPLE_READY` / `EVT_ALERT_HIGH` 事件标志。
3. 中断退出时若唤醒更高优先级消费线程（底半部），内核立即完成抢占切换，由消费线程排空队列、计算滑动均值并输出日志。

## 主要 API

- `example_platform_irq_register()` / `example_platform_irq_trigger()`
- `tx_queue_send(..., TX_NO_WAIT)` / `tx_queue_receive()`
- `tx_event_flags_set()` / `tx_event_flags_get()`

## 依赖组件

- ThreadX
- 平台软中断向量（`WCH_EXAMPLE_SWI`，CMake 自动装配 `example_swi_vector.S`）

## 必要配置宏

- `WCH_EXAMPLE_SWI`（由 `cmake/examples.cmake` 自动启用）

## 硬件要求

支持全部 WCH 青稞单核及双核目标，无需外接引脚，直接触发片内 PFIC 软件中断（IRQ 14）。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-isr-interact --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Interrupt/IsrInteraction
cmake --build build/examples/tx-isr-interact

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Interrupt/IsrInteraction
cmake --build --preset dual-release
```

## 预期运行结果

- 样本按 500、600、700、900 循环。前三次按已有样本取均值，之后只统计最近四次收到的样本。没有丢包时每个完整窗口的均值都是 675，每四条触发一次告警。
  `[00000600][I][TX_ISR_INT] seq=4 sample=900 avg=675 alerts=1 isr=4 drop=0`

## 注意事项

- 在青稞端口下，调用 ThreadX API 的中断必须通过 `WCH_THREADX_IRQ` 汇编入口，不可叠加 `__attribute__((interrupt))` 或自行开启嵌套。
- ISR 内只能使用允许在中断上下文调用的 ThreadX API，等待参数必须为 `TX_NO_WAIT`，且不要调用阻塞串口日志。
