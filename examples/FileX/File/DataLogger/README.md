<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 传感器结构化数据日志示例说明。 -->

# FileX 传感器结构化数据日志（`FileX/File/DataLogger`）

## 示例功能

模拟嵌入式数据采集仪将定长二进制传感器采样帧（含魔数、单调序号、毫秒时间戳、定点温度、供电电压与 CRC-32）连续写入 `SENSOR.LOG`，随后关闭刷新并顺序回放，逐帧验证完整性并计算温度最小/最大/平均值。

## 主要 API

- `fx_file_write()` / `fx_file_read()`
- `fx_media_flush()`
- `fx_ex_crc32_update()`

## 依赖组件

- ThreadX、FileX

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-datalog --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/File/DataLogger
cmake --build build/examples/fx-datalog
```

## 预期结果

- 日志打印写入 32 条采样帧（768 B）、回放统计极值及 `PASS: DataLogger verified`。

## 注意事项

- 工程中在非易失 Flash 上记录日志时，建议按一定批次调用 `fx_media_flush()`，兼顾掉电数据损失窗口与擦写寿命。
