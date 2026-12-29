<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 线程延迟启动、挂起与恢复示例说明。 -->

# ThreadX 线程延迟启动、挂起与恢复（`ThreadX/Thread/SuspendResume`）

## 示例功能

演示如何以 `TX_DONT_START` 创建初始处于挂起态的工作线程，并由高优先级控制线程验证其初始状态后，周期性执行恢复（`tx_thread_resume`）、外部强制挂起（`tx_thread_suspend`）以及工作线程主动自挂起与再次恢复的完整流程。

## 主要 API

- `tx_thread_create()`（配合 `TX_DONT_START`）
- `tx_thread_resume()`
- `tx_thread_suspend()`
- `tx_thread_identify()`
- `tx_thread_info_get()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）
- `TX_ENABLE_STACK_CHECKING`（可选，本仓默认开启）

## 硬件要求

无特殊外设要求，支持全部单核及双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-susp-res --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Thread/SuspendResume
cmake --build build/examples/tx-susp-res

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Thread/SuspendResume
cmake --build --preset dual-release
```

## 预期运行结果

- 启动时首先打印工作线程初始处于 `SUSPENDED` 且计数为 `0`：
  `[00000000][I][TX_SUSP_RES] worker initial state=SUSPENDED beats=0 (TX_DONT_START)`
- 随后每轮打印恢复运行期间的增量、挂起冻结值及自挂起后的状态 `SUSPENDED`：
  `[00000580][I][TX_SUSP_RES] round=1 run_delta=4 frozen=4 self_susp=SUSPENDED`
- `example_count` 每轮递增 1。

## 注意事项

- 切勿使用外部 `tx_thread_suspend()` 强行挂起正在持有互斥量或操作共享外设的线程，否则可能导致其他等待该互斥量的线程永久阻塞。
- 对已处于挂起态或尚未被显式挂起的线程重复调用 `tx_thread_suspend()` / `tx_thread_resume()` 会返回 `TX_SUSPEND_ERROR` / `TX_RESUME_ERROR`。
