<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 多线程并发访问示例说明。 -->

# FileX 多线程并发安全访问（`FileX/File/MultiThreadAccess`）

## 示例功能

协调线程暂时持有 `fx_media_protect`，同时放行两个工作线程打开不同文件。最多等待 500 ms，通过 `tx_mutex_info_get()` 确认两个线程均已阻塞在这把锁上，再释放锁。两个同优先级线程随后各用独立的 `FX_FILE` 句柄交替写入 `TASK_A.BIN` 与 `TASK_B.BIN`。

## 主要 API

- `fx_file_open()` / `fx_file_write()` / `fx_file_read()`
- `tx_event_flags_create()` / `tx_event_flags_set()` / `tx_event_flags_get()`
- `tx_mutex_get()` / `tx_mutex_info_get()` / `tx_mutex_put()` / `tx_thread_relinquish()`

## 依赖组件

- ThreadX、FileX（未定义 `FX_SINGLE_THREAD`）

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-mt --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/File/MultiThreadAccess
cmake --build build/examples/fx-mt
```

## 预期结果

- 先看到 `fx_media_protect: waiting writers=2`。两工作线程各写入 16 条记录，协调线程核对文件长度、每条记录的线程号、序号和校验和后输出 `PASS: MultiThreadAccess verified`。

## 注意事项

- 示例直接持有 FileX 内部互斥量只为观察一次真实的锁等待。一般应用直接调用 FileX API 即可。

- 多个线程不可共享同一个 `FX_FILE` 句柄，也不可同时以 `FX_OPEN_FOR_WRITE` 打开同一个文件（否则后者返回 `FX_ACCESS_ERROR`）；但多个线程可以安全并发操作同一介质上的不同文件，或并发只读同一文件。
