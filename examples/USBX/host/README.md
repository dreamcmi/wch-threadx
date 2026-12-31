<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief Windows USBX 等时上位机源码和编译方法。 -->

# Windows 上位机

[iso_media.cpp](iso_media.cpp) 通过 Windows 设备实例和父节点匹配 USBX 示例。`audio` 使用 WASAPI，`video` 使用 Media Foundation。程序每次只打开一条流，向标准输出逐行写入 JSON 统计。

[WinUSB 回显程序](../Device/IsoLoopback/echo.py) 随设备示例提供。单独运行时显示中文统计，测试脚本传入 `--json` 读取各项计数。

在仓库根目录运行 `python tests/usbx/iso.py build`。[测试工程](../../../tests/usbx/CMakeLists.txt) 单独构建 Windows x64 程序。接板后使用[统一测试命令](../../../tests/usbx/README.md#连接设备并测试)，由脚本检查设备、确定帧率并限制每轮时长。
