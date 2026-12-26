<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核 SDK、镜像和导出工具。 -->

# 单核工具

这些模块由 [tools](../README.md) 下的公共命令调用。

| 文件 | 用途 |
| --- | --- |
| [device.py](device.py) | 根据料号选择 ABI、启动文件、内存分区和可用定时器，为构建和校验解析相同的用户区尺寸 |
| [prepare.py](prepare.py) | 核对官方 ZIP、原厂输入和替换位置，在构建目录内生成单核启动与时钟代码、链接脚本、宏和 CMake 输入 |
| [layout.py](layout.py) | 登记 `single` 镜像、内核、模式和 BIN 名 |
| [image.py](image.py) | 核对 ELF 与 BIN、复位、向量、加载范围、栈、ABI、型号和节拍，确认镜像与所选示例一致 |
| [mrs.py](mrs.py) | 从实际编译命令还原源文件、宏、头文件、链接脚本和器件信息，导出 MRS3 工程 |
| [flash.py](flash.py) | 按原厂 ID 规则识别目标，独立读回并逐字节比对，全部通过后再复位运行 |

切换 `WCH_COMPACT_TICK`、`WCH_PMP` 或用户区尺寸后，请先重新构建。`check.py` 会核对 ELF 的节拍入口与 `WCH_COMPACT_TICK`。开启 PMP 时，U 代码区和数据区的实际字节数须分别符合 `WCH_USER_CODE_SIZE`、`WCH_USER_DATA_SIZE`（含 `auto`）。关闭 PMP 时，两区只按实际用量分别对齐到 4 和 16 字节。

`python tools/mrs.py 构建目录` 将工程放在该目录的 `mrs3/` 下。MRS3 的单核模板固定用 `-Os`，便于同一套工程格式兼顾小容量芯片。CMake 中 RAM 大于 8 KiB 的 Release 默认用 `-O3`。两者的二进制和栈用量可能不同，比较时要用各自的 ELF 和 BIN。修改定时器、ABI 或预留堆后重新构建并导出。

离线使用 `python tools/flash.py 构建目录 single --plan` 查看镜像摘要和芯片识别条件。连接实板前先看[烧录预览与校验](../README.md#烧录预览与校验)。CH592 的 `0x92` 和其他系列重复，需同时确认 `marchid`。仅有系列号时不能识别封装，实际下载前还要核实丝印和容量。无可靠 ID 时拒绝自动连接，不退回其他型号。
