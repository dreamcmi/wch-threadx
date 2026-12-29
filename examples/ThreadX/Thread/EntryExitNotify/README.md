<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 线程进入与退出通知示例说明。 -->

# ThreadX 线程进入与退出通知（`ThreadX/Thread/EntryExitNotify`）

## 示例功能

演示通过 `tx_thread_entry_exit_notify()` 为目标线程注册生命周期回调函数，分别在“线程自然返回完成（`TX_COMPLETED`）”与“线程被外部 `tx_thread_terminate()` 强制终止（`TX_TERMINATED`）”两种场景下，核验 `TX_THREAD_ENTRY` 与 `TX_THREAD_EXIT` 通知均准确触发。

## 主要 API

- `tx_thread_entry_exit_notify()`
- `tx_thread_create()`（配合 `TX_DONT_START`）
- `tx_thread_resume()` / `tx_thread_terminate()` / `tx_thread_reset()`
- `tx_thread_info_get()`

## 依赖组件

- ThreadX

## 必要配置宏

- 不得定义 `TX_DISABLE_NOTIFY_CALLBACKS`（本仓默认启用通知回调）
- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）

## 硬件要求

无特殊外设要求，支持全部单核及双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-entry-exit --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Thread/EntryExitNotify
cmake --build build/examples/tx-entry-exit

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Thread/EntryExitNotify
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮完成 1 次自然返回退出和 1 次强制终止退出，`entries` 与 `exits` 每轮各增加 2：
  `[00000180][I][TX_ENTRY_EXIT] round=1 entries=2 exits=2 last_in=100 last_out=180`
- `example_count` 每轮递增 1。

## 注意事项

- 若需捕获线程**首次**进入事件，应先以 `TX_DONT_START` 创建线程，注册 `tx_thread_entry_exit_notify()` 后再调用 `tx_thread_resume()`。
- `TX_THREAD_EXIT` 回调触发时目标线程仍在收尾退场阶段，**禁止**在回调内调用 `tx_thread_reset()`、`tx_thread_delete()` 或任何阻塞服务。
- `tx_thread_reset()` 不会清除已注册的通知回调函数；传入 `TX_NULL` 可注销回调。
