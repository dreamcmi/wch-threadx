<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 线程终止、重置与安全删除示例说明。 -->

# ThreadX 线程终止、重置与安全删除（`ThreadX/Thread/TerminateResetDelete`）

## 示例功能

演示线程的完整生命周期管理闭环：动态创建（复用静态控制块与栈）-> 验证运行中直接删除返回 `TX_DELETE_ERROR` -> 调用 `tx_thread_terminate()` 终止 -> 调用 `tx_thread_reset()` 重建初始栈帧并用 `tx_thread_resume()` 从入口重新启动 -> 再次终止后调用 `tx_thread_delete()` 安全删除并进入下一轮重建。

## 主要 API

- `tx_thread_create()`
- `tx_thread_terminate()`
- `tx_thread_reset()`
- `tx_thread_resume()`
- `tx_thread_delete()`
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
cmake -G Ninja -B build/examples/tx-term-rst --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Thread/TerminateResetDelete
cmake --build build/examples/tx-term-rst

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Thread/TerminateResetDelete
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮完成一次 `create -> terminate -> reset -> resume -> terminate -> delete`，`entries` 每轮增加 2（首次启动 + 重置后重启）：
  `[00000300][I][TX_TERM_RST] cycle=1 entries=2 last_val=1004 deleted=OK`
- `example_count` 每轮递增 1。

## 注意事项

- 只有处于 `TX_COMPLETED` 或 `TX_TERMINATED` 状态的线程才能调用 `tx_thread_reset()` 或 `tx_thread_delete()`；否则分别返回 `TX_NOT_DONE` 或 `TX_DELETE_ERROR`。
- `tx_thread_terminate()` 不会自动释放该线程已持有的互斥量或动态内存，生产代码应优先通过事件通知让线程自行清理并优雅退出。
- `tx_thread_reset()` 之后线程处于 `TX_SUSPENDED`，必须再调用 `tx_thread_resume()` 才会重新投入运行。
