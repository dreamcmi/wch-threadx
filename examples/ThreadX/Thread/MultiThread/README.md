<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 多线程创建与协同运行示例说明。 -->

# ThreadX 多线程创建与协同运行（`ThreadX/Thread/MultiThread`）

## 示例功能

创建采样（`sensor`，中优先级）、处理（`process`，高优先级）和监控（`monitor`，低优先级）三个静态线程。采样线程周期生成数据并通过信号量唤醒处理线程，监控线程定期汇总各线程进度并更新全局心跳计数 `example_count`。

## 主要 API

- `tx_thread_create()`
- `tx_thread_sleep()`
- `tx_semaphore_create()`
- `tx_semaphore_put()`
- `tx_semaphore_get()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）
- `TX_ENABLE_STACK_CHECKING`（可选，本仓默认开启）

## 硬件要求

无特殊外设要求。三个线程各用一块 `TX_EX_STACK_SMALL` 静态栈。CH32V003F4P6 的 2 KiB RAM 放不下本例。其他小容量目标请先核对链接结果。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-multi --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Thread/MultiThread
cmake --build build/examples/tx-multi

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Thread/MultiThread
cmake --build --preset dual-release
```

## 预期运行结果

- 每 600 ms 监控线程输出一次汇总日志，可见 `produced` 与 `processed` 同步增长：
  `[00000600][I][TX_SAMPLE] report=1 produced=3 processed=3 acc=606`
- 在无串口目标上，调试器可观察 `example_count` 随已处理采样数持续递增。

## 注意事项

- 三个线程按职责划分优先级：高优先级线程在无数据时须阻塞等待，防止饿死低优先级线程。
- 实际工程中若需传递多字段采样报文，应改用消息队列 `TX_QUEUE` 代替单个共享变量。
