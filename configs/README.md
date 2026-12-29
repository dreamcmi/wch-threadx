<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 按芯片核数存放内核和时基配置文件。 -->

# 配置目录（`configs/`）

这里放面向用户的编译期配置文件（比如 ThreadX 裁剪宏、节拍频率、定时器编号），不涉及底层驱动实现。

- [ux_device_common.h](ux_device_common.h) 由单核和双核的 `ux_user.h` 引入，统一设置 USBX 设备容量、端点缓冲归属和 CDC ACM 的零拷贝与 ZLP 策略。
- [single/](single/README.md) 按可用 RAM 选择线程栈、中断栈和软件定时器执行方式，另有 FileX、LevelX 和 USBX 设备栈配置。
- [dual/](dual/README.md) 放 H4 两个核共用的 `tx_user.h` 和 `wch_timers.h`，以及 H417 USBFS 和 USBHS 设备配置。

内核、端口汇编、EVT 驱动和应用使用同一组配置。改完后要一起重新构建，使用 MRS 3 时还要重新导出工程。
