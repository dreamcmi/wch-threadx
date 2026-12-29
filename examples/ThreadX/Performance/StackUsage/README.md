<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 多线程栈使用率与最高水位统计示例说明。 -->

# ThreadX 多线程栈水位监控（`ThreadX/Performance/StackUsage`）

## 示例功能

演示如何结合 ThreadX 的栈填充检查机制（`TX_ENABLE_STACK_CHECKING`，创建线程时将整块栈预填充为 `0xEF`）与 `tx_example_stack_high_water()` 扫描算法，实时监控各线程历史最高栈占用字节数、剩余裕量及使用率百分比：

- `light`：轻量线程，保持较低栈水位。
- `deep` 先无递归休眠一拍记录基线，再逐轮加深调用栈，并在最深一层持有各层局部数组休眠一拍。每次唤醒后检查高水位未回退，达到最大深度时还须超过基线。
- `monitor`：每 500 ms 扫描并打印全部 3 个线程的栈水位报表。

## 主要 API

- `tx_example_stack_high_water()`（扫描 `TX_STACK_FILL` 哨兵字节）
- `tx_thread_stack_error_notify()`（已在平台统一入口 `example_app_entry.c` 中注册）

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_ENABLE_STACK_CHECKING`（[tx_user.h](../../../../configs/tx_user.h) 默认开启）

## 硬件要求

无特殊外设要求，支持全部单核及双核目标（递归层数已按栈容量自动适配）。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-perf-stack --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Performance/StackUsage
cmake --build build/examples/tx-perf-stack

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Performance/StackUsage
cmake --build --preset dual-release
```

## 预期运行结果

- 每 500 ms 输出各线程历史最高栈使用情况。比较同一个 `deep` 线程的 `baseline` 和 `peak`，数值随编译配置变化。开启栈检查时可用容量会扣除栈顶哨兵。
  ```text
  [00000500][I][TX_STACK] === stack usage #1 ===
  [00000500][I][TX_STACK]   depth=2 baseline=... B peak=... B
  [00000500][I][TX_STACK]   light: used= ... / 1020 B (...) free=... B
  [00000500][I][TX_STACK]   deep: used= ... / 1532 B (...) free=... B
  [00000500][I][TX_STACK]   monitor: used= ... / 1532 B (...) free=... B
  ```

## 注意事项

- 哨兵扫描反映的是自线程创建以来的**历史峰值（High-Water Mark）**，而不是当前瞬时 `sp` 深度。
- 生产固件估算栈大小时，应在实测峰值基础上预留充足中断/异常嵌套与最坏调用路径裕量（本仓青稞端口已将中断切换至独立 `irq_stack`，不会叠加到线程栈，但仍需预留一次完整异常抢占帧空间）。
