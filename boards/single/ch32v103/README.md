<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32V103 USBHD 全速设备口的引脚、时钟、供电检测和中断。 -->

# CH32V103 全速 USB 设备口

CH32V103C6T6、C8T6、C8U6、R8T6 的 USBHD 都接 **PA11（D−）和 PA12（D+）**，见 [CH32V103DS0 V1.2](https://file.wch.cn/download/file?id=311) 第 2 章。CH32V103EVT-2.9 把这一路称为 USBFS。构建[等时回显](../../../examples/USBX/Device/IsoLoopback/README.md)时，将 `$part` 换成实际料号的小写形式，`$port` 选 `FS`。

[usbfs.c](usbfs.c) 提供 `wch_usbfs_clock_init()`。板上使用 8 MHz 外部晶振，启动代码把主 PLL 配为 72 MHz。回调核对时钟后，按原厂 `CH372Device` 的方式用 PVD 第 6 档区分 3.3 V 和 5 V 供电。等待比较器稳定时使用 ThreadX 睡眠，采样后恢复 PVD 配置。随后选择 USB 引脚和供电档位，把 PLL 时钟除以 1.5 得到 48 MHz，再打开 USBFS 的 AHB 时钟。

[中断向量](../../../soc/common/vectors.S)使用 `USBFS_IRQHandler`，编号 59。[寄存器映射](../../../ports/usbx/usbfs/usbfs_regs_ch5xx.h)与 CH5xx 共用端点应答位和 16 位 DMA 地址检查。V103 按令牌识别 SETUP，EP1～3 的发送长度和公共接收长度按 16 位访问。

EP1 和 EP2 的等时包上限为 64 B。EP3 在单向、单缓冲时可传 1023 B，见 [CH32xRM V2.0](https://file.wch.cn/download/file?id=328) 表 21-6 前的等时模式说明。C6T6 的 SRAM 为 10 KiB，驱动只为 EP1、EP2 预留接收区，EP3 仅用作 IN。应用可提交的包长还受 [USBX 缓冲配置](../../../ports/usbx/usbfs/README.md#等时端点)限制。
