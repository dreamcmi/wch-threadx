<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 已适配组件文档和专题指南索引。 -->

# 文档索引

已适配的四个组件各有独立文档，另附两篇专题说明：

| 组件 / 专题 | 文档 | 内容 |
| --- | --- | --- |
| ThreadX 内核 | [threadx.md](threadx.md) | 164 个料号清单、实板结果、手动移植步骤与排错 |
| TraceX | [tracex.md](tracex.md) | 事件追踪原理、时间戳、移植配置和 `.trx` 导出 |
| NetX Duo | [netxduo.md](netxduo.md) | V307 10M / V317 100M 零拷贝驱动、实测速率和移植方法 |
| USBX | [usbx.md](usbx.md) | V317 高速/全速及双口设备栈（CDC ACM / WinUSB）、速率和移植方法 |
| M/U 用户态与 PMP | [user-mode.md](user-mode.md) | 可选特权级隔离、双栈与 ECALL 机制、核级支持表和故障排查 |
| 给仓库加新板子 | [add-target.md](add-target.md) | 往本仓库登记新芯片、接入构建和导出 MRS3 工程的步骤 |

只想先编译烧录看现象，看[根目录快速上手](../README.md#先跑起来)。后续要补测的芯片和待接入组件（FileX、LevelX 等）看[适配计划](../ROADMAP.md)。
