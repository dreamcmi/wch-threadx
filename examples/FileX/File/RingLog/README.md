<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 定容循环日志文件示例说明。 -->

# FileX 定容循环日志（`FileX/File/RingLog`）

## 示例功能

实现嵌入式设备常用的定容循环日志文件 `RING.LOG`（头部索引 + 8 个定长记录槽，总大小恒定为 176 B）：连续写入 14 条事件记录后触发 6 次槽位回绕覆写，文件长度不增长；随后从最旧有效槽位顺序回放最新的 8 条记录（`seq=7..14`）并逐条校验 CRC-32。

## 主要 API

- `fx_file_seek()`
- `fx_file_read()` / `fx_file_write()`
- `fx_ex_crc32_update()`

## 依赖组件

- ThreadX、FileX

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-ringlog --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/File/RingLog
cmake --build build/examples/fx-ringlog
```

## 预期结果

- 日志打印 `ring size=176 B total=14 oldest_slot=6 retaining seq 7..14`，依次列出槽位 6、7、0..5 的记录，并输出 `PASS: RingLog wrap-around verified`。

## 注意事项

- 每次追加和最终回放前，先核对文件长度、头标识、容量、累计条数及下一槽位。只有这些值与工作线程的独立计数一致时才会定位记录。回放时要求恰好 8 条，并逐条核对序号、事件码、数值和 CRC-32。
- 本例先写数据槽再更新头部索引，若配合 FileX 容错或双头镜像机制，可进一步防止在更新头部瞬间掉电导致的索引撕裂。
