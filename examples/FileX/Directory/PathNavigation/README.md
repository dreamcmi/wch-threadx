<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 默认目录切换与线程局部路径示例说明。 -->

# FileX 默认目录与线程局部路径（`FileX/Directory/PathNavigation`）

## 示例功能

演示 FileX 的两级工作目录机制：

- **全局默认目录**（`fx_directory_default_set()` / `fx_directory_default_get_copy()`）：全介质共享；
- **线程局部路径**（`fx_directory_local_path_set()` / `fx_directory_local_path_clear()`）：绑定到当前 ThreadX 线程控制块（`tx_thread_filex_ptr`），允许不同线程在各自工作目录下安全使用相对路径互不干扰。

## 主要 API

- `fx_directory_default_set()` / `fx_directory_default_get_copy()`
- `fx_directory_local_path_set()` / `fx_directory_local_path_get_copy()` / `fx_directory_local_path_clear()`
- `fx_file_create()` / `fx_directory_information_get()`

## 依赖组件

- ThreadX、FileX（未定义 `FX_NO_LOCAL_PATH`）

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-path --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/Directory/PathNavigation
cmake --build build/examples/fx-path
```

## 预期结果

主线程读回全局路径 `/CFG`，辅助线程读回局部路径 `/DATA`。两者均以相对名 `ITEM.TXT` 创建文件。切回根目录后，主线程按绝对路径查询 `/CFG/ITEM.TXT` 和 `/DATA/ITEM.TXT`，确认二者都是长度为 0 的普通文件。关闭卷后打印 `PASS: PathNavigation verified`。

## 注意事项

- `fx_directory_information_get()` 至少需要一个非空输出指针。示例同时读取属性和文件长度。若所有输出都传 `FX_NULL`，FileX 会返回 `FX_PTR_ERROR`（`0x18`）。
- `FX_LOCAL_PATH` 结构体包含完整路径与长名缓冲（约 640 B），务必使用静态变量分配，且在其释放前调用 `fx_directory_local_path_clear()`。
