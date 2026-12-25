<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 按芯片核数与场景拆分的极简可运行示例目录。 -->

# 示例目录（`examples/`）

本目录按单个主题拆分为多份独立示例，直接可编可跑，不混入测试探针、压测逻辑或成片 `#ifdef` 开关。通过 `-DWCH_EXAMPLE=<名称>` 即可切换（默认 `auto`）。

- [single/](single/README.md)：单核示例，拆分为 `basic`（单线程休眠）、`timer`（定时器 + 信号量）、`queue`（双线程消息队列）和 `user_mode`（M/U 混合态）。
- [dual/](dual/README.md)：双核示例，拆分为 `basic`（单线程）、`timer`（定时器 + 信号量）、`queue`（双线程消息队列）、`amp`（双核 AMP 握手）以及 `user_mode` / `user_amp`（M/U 混合态）。

API 回归、故障注入、性能测量和 ThreadX 官方测试套件单独保存在本地 `tests/`，示例不依赖这些文件。
