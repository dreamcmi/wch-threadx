<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 已适配组件文档和专题指南索引。 -->

# 文档索引

各组件的移植和使用说明见下表。

| 组件 / 专题 | 文档 | 内容 |
| --- | --- | --- |
| ThreadX 内核 | [threadx.md](threadx.md) | 164 个料号清单、实板结果、手动移植步骤与排错 |
| TraceX | [tracex.md](tracex.md) | 事件追踪原理、时间戳、移植配置和 `.trx` 导出 |
| FileX 文件系统 | [filex.md](filex.md) | FAT12 RAM 盘、文件定位和覆盖写、卸载后读回、TraceX 排错 |
| LevelX 磨损均衡 | [levelx.md](levelx.md) | 片内 Flash 和 SPI NOR 的分区、块回收、读写速度和换板步骤 |
| NetX Duo | [netxduo.md](netxduo.md) | V307 10M / V317 100M / H417 100M 驱动、实测速率、Addons、NetX Secure 和 NetX Crypto 移植方法 |
| USBX | [usbx.md](usbx.md) | H417 P1 全速和 P2 高速、V317 P4 高速和 P6 全速、X315 P1 高速、CH585M P1 全速或 P4 高速以及 CH592F 全速 CDC ACM 的接入与验证范围 |
| M/U 用户态与 PMP | [user-mode.md](user-mode.md) | 可选特权级隔离、双栈与 ECALL 机制、核级支持表和故障排查 |
| 给仓库加新板子 | [add-target.md](add-target.md) | 往本仓库登记新芯片、接入构建和导出 MRS3 工程的步骤 |

只想先编译烧录看现象，看[根目录快速上手](../README.md#先跑起来)。后续要补测的芯片和待接入组件看[适配计划](../ROADMAP.md)。
