<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 线程栈水位检查与溢出通知示例说明。 -->

# ThreadX 栈水位检查与溢出通知（`ThreadX/Thread/StackCheckOverflow`）

## 示例功能

演示 Eclipse ThreadX 的运行期栈检查机制：通过扫描 `0xEF` 填充模式（`tx_example_stack_high_water()`）监测线程历史最高栈占用，并注册自定义 `tx_thread_stack_error_notify()` 回调，在不破坏任何相邻内存的前提下，通过改写专用探针线程自身的栈底哨兵字安全演示内核触发栈溢出通知的全过程。

## 主要 API

- `tx_thread_stack_error_notify()`
- `tx_thread_create()`
- `tx_example_stack_high_water()`
- `tx_semaphore_create()` / `tx_semaphore_get()` / `tx_semaphore_put()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_ENABLE_STACK_CHECKING`（必须开启以启用运行时栈检查与 `tx_thread_stack_error_notify()`，本仓默认开启）
- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）

## 硬件要求

无特殊外设要求，支持全部单核及双核目标（自动根据 `WCH_RAM_KB` 调整递归探针帧大小）。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-stack-chk --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Thread/StackCheckOverflow
cmake --build build/examples/tx-stack-chk

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Thread/StackCheckOverflow
cmake --build --preset dual-release
```

## 预期运行结果

- 启动时打印探针线程栈总容量与初始高水位：
  `[00000040][I][TX_STACK_CHK] probe stack total=1532 baseline_used=240 free=1292`
- 每轮打印递归调用后的高水位、`monitor` 栈高水位以及栈错误通知累计触发次数 `notify_hits`：
  `[00000060][I][TX_STACK_CHK] round=1 probe_hw=416/1532 mon_hw=352/1020 notify_hits=1`
- `example_count` 每轮递增 1。

## 注意事项

- `tx_thread_stack_error_notify()` 注册的回调在**关中断**状态下执行，不可阻塞、不可调用大多数 ThreadX 服务，也不可输出长串口日志。
- 生产环境遇到真实栈溢出时绝不可简单恢复哨兵继续运行，而应像本例的 `else` 分支一样记录故障线程控制块并安全停机或复位。
- 开启 `TX_ENABLE_STACK_CHECKING` 时，ThreadX 会在栈区顶部预留 4 字节哨兵字，因此 `tx_thread_stack_size` 比传入的数组长度略小 4 字节。
