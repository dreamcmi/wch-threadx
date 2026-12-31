<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 测试脚本的调用入口和各模块的用途。 -->

# USBX 测试脚本

从仓库根目录运行 `python tests/usbx/iso.py --help`。构建和上板步骤见[使用说明](../README.md)。

| 模块 | 用途 |
| --- | --- |
| [__init__.py](__init__.py) | 示例目录、序列号、类名、PID、工具与输出路径 |
| [firmware.py](firmware.py) | 从工程清单列出目标和控制器，调用 CMake 构建示例并记录摘要 |
| [image.py](image.py) | 核对 ELF、链接映射、USB 中断入口、DMA 缓冲区和烧录镜像 |
| [device.py](device.py) | 查询 USB 设备及上游集线器，匹配速率和端点参数 |
| [run.py](run.py) | 安排轮次，启动上位机，检查收发结果并逐轮保存报告 |
| [review.py](review.py) | 离线复核通过记录，汇总最近一次结果 |
