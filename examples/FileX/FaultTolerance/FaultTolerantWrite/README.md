<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 容错写入示例说明。 -->

# FileX 容错事务写入（`FileX/FaultTolerance/FaultTolerantWrite`）

## 示例功能

演示如何启用 FileX 官方容错模块（`FX_ENABLE_FAULT_TOLERANT`）保护关键文件的 FAT 链修改与目录项更新：

1. 在 `fx_media_open()` 之后立即调用 `fx_fault_tolerant_enable()` 分配 3072 B 容错日志缓冲与盘上日志簇链；
2. 用 `PARAM_A.CFG` 保存 V1 配置，随后只写 `PARAM_B.CFG`。每份记录包含版本、定长正文及覆盖这两项的 CRC-32；
3. 在提交 A、创建空 B、写 B 正文和追加 B 的 CRC-32 后分别刷新、卸载、重新挂载、启用容错日志。按长度及校验值筛选副本，再选择有效副本中的最新版本。每一步也校验原有 A 的每个字节。

## 主要 API

- `fx_fault_tolerant_enable()`
- `fx_file_create()` / `fx_file_write()` / `fx_file_read()` / `fx_ex_crc32_update()`
- `fx_media_flush()` / `fx_media_close()`

## 依赖组件

- ThreadX、FileX

## 必要配置宏

- `FX_ENABLE_FAULT_TOLERANT`（由 `cmake/examples.cmake` 为本目录自动注入；内部自动开启 `FX_FAULT_TOLERANT` 与 `FX_FAULT_TOLERANT_DATA`）

## 硬件要求

无需外部存储硬件，建议目标 RAM ≥ 32 KiB（如 `ch32v307rct6`、`ch32v317wcu6`、`ch32h417qeu6`）。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-ft --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/FaultTolerance/FaultTolerantWrite
cmake --build build/examples/fx-ft
```

## 预期结果

- 容错日志占用 6 个簇（3072 B）。前三次重挂载显示 `valid A=1 B=0 selected V1`，最后一次显示 `valid A=1 B=1 selected V2` 和 `PASS: FaultTolerantWrite verified`。

## 注意事项

- 这里只验证 RAM 盘在四个正常关闭边界上的选版。断电会清空 RAM，不能据此判定写入中途掉电时的物理介质恢复能力。介质读写报错会停止示例，防止把 I/O 故障当成空副本。

- 容错机制在首次启用时需要占用至少 3072 B 连续空闲簇作为日志文件，且每次重新打开介质后都必须立刻调用 `fx_fault_tolerant_enable()` 才能执行崩溃恢复。
- `g_ft_scratch` 缓冲大小须为 `FX_FAULT_TOLERANT_MINIMAL_BUFFER_SIZE`（3072 B）并在介质关闭前持续有效。
