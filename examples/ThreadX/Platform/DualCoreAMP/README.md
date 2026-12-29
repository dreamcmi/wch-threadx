<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32H417 双核 AMP 示例说明。 -->

# CH32H417 双核 AMP 核间握手（`ThreadX/Platform/DualCoreAMP`）

## 示例功能

演示 CH32H417 双核非对称多处理（AMP）运行模型：V3F 与 V5F 两核各自独立链接、独立启动一套 ThreadX 内核，不共享任何 ThreadX 控制块或句柄，通过片内共享 SRAM、硬件信号量（HSEM）与双核邮箱（IPC）完成严格保序校验的核间握手（`amp_poll()`）：

- **纯 M 态模式**（默认）：每 10 ms 调用一次 `amp_poll()` 推进核间序号交换与校验，每秒输出一次本核运行秒数与对端确认序号。
- **M/U 混合态模式**（`-DWCH_USER_MODE=ON`，含可选 `WCH_PMP=ON`）：每核创建一个 U 态生产线程每 10 ms 经由 ECALL 队列向 M 态协调线程上报计数，由 M 态线程负责调用 `amp_poll()` 与串口输出；即使 U 态异常退出，M 态线程仍继续推进握手以防对端误判超时。

## 主要 API

- `amp_poll()`（[soc/ch32h4/platform.h](../../../../soc/ch32h4/platform.h) / [soc/ch32h4/amp.c](../../../../soc/ch32h4/amp.c)）
- `tx_thread_create()` / `tx_thread_sleep()`
- M/U 模式下额外使用：`wch_user_thread_create()`、`wch_u_sleep()`、`wch_u_queue_send()`

## 依赖组件

- ThreadX
- CH32H417 双核 AMP 驱动（`soc/ch32h4/amp.c`，由 `cmake/dual/images.cmake` 为 `amp_v3f` / `amp_v5f` 自动链接）

## 必要配置宏

- `WCH_AMP`（双核 AMP 镜像自动定义）
- `WCH_USER_MODE` / `WCH_PMP`（可选，开启 M/U 混合态 AMP）

## 硬件要求

仅适用于双核目标，输出合并镜像 `amp_pair.bin`（含 V3F + V5F 双核固件）。本示例的[实板短测](../../README.md#实板验证范围)使用 CH32H417QEU6 和纯 M 态。

## 初始化及运行方法

```powershell
# 纯 M 态双核 AMP（生成 build/examples/dual-release/amp_pair.bin）
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Platform/DualCoreAMP
cmake --build --preset dual-release

# M/U + PMP 混合态双核 AMP（生成 build/examples/dual-user/amp_pair.bin）
cmake --preset dual-user -DWCH_EXAMPLE=ThreadX/Platform/DualCoreAMP
cmake --build --preset dual-user
```

## 预期运行结果

- 将 `amp_pair.bin` 烧录至 CH32H417 开发板后，V3F 串口每秒输出本核与对端（V5F）持续增长的握手进度：
  `[00001000][I][TX_AMP_V3F] sec=1 peer=100 tick=1000`
  `[00002000][I][TX_AMP_V3F] sec=2 peer=200 tick=2000`
- 若对端核超过 5 秒无进展、共享区魔数损坏或序号跳变，`amp_poll()` 会立即触发对应故障码停机（`WCH_FAULT_AMP_TIMEOUT` / `WCH_FAULT_AMP_HEADER` / `WCH_FAULT_AMP_SEQ`）。

## 注意事项

- 两核严禁直接互相传递 ThreadX 控制块指针（如信号量、队列或线程句柄）；跨核通信必须通过共享内存协议、硬件互斥（HSEM）与 `fence iorw, iorw` 内存屏障完成。
- 使用 `amp_pair.bin` 烧录双核组合镜像。指定本示例时，独立镜像 `v3f.bin` / `v5f_pair.bin` 自动回退运行单核 `SingleThread`。
- 若调试器暂停了一个核，请及时恢复两核运行。只有一核运行时，握手无法推进，可能触发超时。
