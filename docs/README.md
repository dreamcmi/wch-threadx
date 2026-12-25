<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 移植教程、接口速查和文档归档约定。 -->

# ThreadX 移植与使用

第一次用 H417，先按[快速上手](../README.md#先跑起来)烧录计数器示例。准备改代码时，按下面的分工找对应的文档。

| 想做什么 | 看哪篇 |
| --- | --- |
| 加一块开发板，或给新系列接入构建、工具和回归 | [新增目标](add-target.md) |
| 查某个单核芯片用哪套 EVT、如何选 TIM 或发现时钟问题 | [单核青稞移植](single.md) |
| 移植内核、接入外设中断、改节拍或调试 AMP | [H417 基础移植](porting.md) |
| 把一个 M 线程改到 U 态，单步跟踪换栈、阻塞和恢复 | [M/U 移植教程](user-mode-porting.md) |
| 查创建参数、系统调用、栈大小和 PMP 权限 | [M/U 接口速查](user-mode.md) |

## 新文档放哪里

`docs/` 只放移植、使用和排错时需要长期查阅的内容。示例用法和各目录的文件分工写在对应的 `README.md` 里。新增芯片和组件的计划更新到 [ROADMAP.md](../ROADMAP.md)。

测试步骤放在本地套件的 `tests/README.md`。实测报告和对应的图表、数据按芯片放在 `tests/results/`。教程里需要解释某个取舍时，写清原因。每次跑出来的临时日志留在 `build/board/`。
