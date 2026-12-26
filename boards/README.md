<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 开发板板级引导目录说明。 -->

# 开发板目录（`boards/`）

按芯片核数选择板级 `main` 入口、时钟、串口和故障处理。构建时由 `WCH_BOARD_ID` 区分完整料号。

- [image_id.h](image_id.h) 由各板的 `boot.c` 引入一次。它在 ELF 和 BIN 中保留 `wch_image_id`，记录完整料号、运行核、H4 的 `Run_Core` 和固件用途。H4 的[板级引导](dual/boot.c)还用独立的 `wch_h4_timers` 记录两核时基。
- [dual/](dual/README.md) 放 CH32H417QEU6 官方板和其他 H4 封装共用的双核启动代码。
- [single/](single/README.md) 是单核通用板。它只初始化时钟和内核，留出串口、LED 和调试引脚。

如果以后把工程搬到同系列（CH32H417/416/415）的另一块自制板子上，主要核对三件事：外部晶振频率（EVT 默认按 25 MHz HSE 配时钟）、串口引脚（官方板默认走 USART2 的 PA2）以及芯片 Flash/SRAM 容量。
