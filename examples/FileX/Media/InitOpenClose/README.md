<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 介质初始化、打开与关闭示例说明。 -->

# FileX 介质初始化、打开与关闭（`FileX/Media/InitOpenClose`）

## 示例功能

演示 Eclipse FileX 的标准初始化顺序与介质生命周期管理：

1. 在 `example_init()`（即 `tx_application_define()` 阶段）仅调用 `fx_system_initialize()` 并创建工作线程；
2. 在 ThreadX 线程上下文中格式化并打开 RAM Disk；
3. 检查 `FX_MEDIA` 中的几何信息（总扇区数、扇区大小、簇大小、空闲簇数）；
4. 关闭介质验证 `FX_MEDIA_CLOSED_ID`，再免格式化重新打开并最终安全卸载。

## 主要 API

- `fx_system_initialize()`
- `fx_media_format()`
- `fx_media_open()`
- `fx_media_flush()`
- `fx_media_close()`

## 依赖组件

- ThreadX、FileX（含上游 `_fx_ram_driver`）

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/fx-init-open --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/Media/InitOpenClose
cmake --build build/examples/fx-init-open

# CH32H417QEU6，V3F 引导、V5F 单核
cmake --preset dual-release -B build/examples/fx-init-open-h417 -DWCH_EXAMPLE=FileX/Media/InitOpenClose
cmake --build build/examples/fx-init-open-h417 --target single_v5f
```

## 预期结果

- 日志依次输出格式化、打开几何信息、关闭成功、免格式化重开成功及 `PASS: InitOpenClose complete`。
- 完成后进入 1 s 周期心跳，调试器可见 `example_count` 稳定递增。

## 注意事项

- 切勿在 `example_init()` / `tx_application_define()` 中直接调用 `fx_media_open()` 或文件操作，因为 FileX 内部会创建和获取 ThreadX 互斥量。
