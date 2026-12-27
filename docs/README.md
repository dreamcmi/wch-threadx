<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 移植教程、接口速查和文档归档约定。 -->

# ThreadX 移植与使用

第一次用 H417，先按[快速上手](../README.md#先跑起来)烧录计数器示例。准备改代码时，按下面的分工找对应的文档。

| 想做什么 | 看哪篇 |
| --- | --- |
| 加一块开发板，或给新系列接入构建和工具 | [新增目标](add-target.md) |
| 查某个单核芯片用哪套 EVT、如何选 TIM 或发现时钟问题 | [单核青稞移植](single.md) |
| 移植内核、接入外设中断、改节拍或调试 AMP | [H417 基础移植](porting.md) |
| 用 TraceX 查看线程、队列和中断事件 | [启用追踪与导出 .trx 文件](tracex.md) |
| 用 NetX Duo 直连测试 V307 和 V317 | [接线和回显](../examples/single/README.md#netx-duo-直连回显)、[驱动和包所有权](../ports/netxduo/eth/README.md) |
| 用 USBX 测试 CH32V317WCU6 高速口、全速口及双口 | [接线与供电](../boards/single/ch32v317/README.md#双口供电)、[CDC ACM 和 WinUSB 回显](../examples/single/README.md#usbx-高速虚拟串口)、[USBHS 与 USBFS 驱动](../ports/usbx/README.md) |
| 把一个 M 线程改到 U 态，单步跟踪换栈、阻塞和恢复 | [M/U 移植教程](user-mode-porting.md) |
| 查创建参数、系统调用、栈大小和 PMP 权限 | [M/U 接口速查](user-mode.md) |

## 新文档放哪里

`docs/` 只放移植、使用和排错时需要长期查阅的内容。示例用法和各目录的文件分工写在对应的 `README.md` 里。新增芯片和组件的计划更新到 [ROADMAP.md](../ROADMAP.md)。

教程中简要解释设计取舍。已支持的型号和历史验证结果见[工程入口](../README.md)。
