<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 中断临界区保护示例说明。 -->

# ThreadX 中断临界区保护（`ThreadX/Interrupt/CriticalSection`）

## 示例功能

演示使用 ThreadX 移植层提供的 `TX_INTERRUPT_SAVE_AREA`、`TX_DISABLE`、`TX_RESTORE` 宏保护线程与定时器回调/ISR 共享的多字段数据结构：

- 两个不同优先级的线程和一个 10 ms 周期定时器并发更新 `shared_record_t` 中的计数与校验和。
- 重点演示 **嵌套临界区安全保存与恢复**：外层函数 `atomic_update_shared()` 关中断后调用同样含 `TX_INTERRUPT_SAVE_AREA` / `TX_DISABLE` / `TX_RESTORE` 的 `nested_commit_checksum()`，内层 `TX_RESTORE` 恢复的是外层保存的“关中断”状态，不会提前开中断。
- 每次快照读取后断言总序号与分项之和及校验和严格相等，无数据撕裂。

## 主要 API

- `TX_INTERRUPT_SAVE_AREA`
- `TX_DISABLE`
- `TX_RESTORE`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_DISABLE_INLINE`（本仓青稞端口默认开启内联 `csrrci` / `mstatus` 临界区）
- 兼容 `TX_TIMER_PROCESS_IN_ISR`

## 硬件要求

无特殊外设要求，支持全部单核及双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-isr-crit --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Interrupt/CriticalSection
cmake --build build/examples/tx-isr-crit

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Interrupt/CriticalSection
cmake --build --preset dual-release
```

## 预期运行结果

- 每 250 ms 输出一次累计更新计数，持续通过不变量断言（`chk=OK`）：
  `[00000250][I][TX_CRIT] round=10 seq=435 a=200 b=210 tmr=25 chk=OK`

## 注意事项

- 中断临界区会直接拉长中断响应延迟，临界区内只应执行极短的内存读写，**严禁调用任何可能阻塞的 ThreadX API 或耗时外设输出**。
- 仅线程间共享且耗时较长的临界区应优先使用互斥量（`TX_MUTEX`），而非关闭全局中断。
- `TX_INTERRUPT_SAVE_AREA` 会在当前作用域声明局部变量 `interrupt_save`；需要嵌套时请封装到独立函数或子代码块中。
