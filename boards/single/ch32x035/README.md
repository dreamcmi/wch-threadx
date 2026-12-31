<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32X033、CH32X035 和 CH643 的 USBFS 设备接线及供电检测。 -->

# CH32X033、CH32X035 和 CH643 的全速设备口

PC16 接 USB D−，PC17 接 D+，板与电脑共地。部分封装的 PC16 与 PC11、PC17 与 PC10 在芯片内部相连，使用 USB 时要避开这些复用引脚。PC17 参与启动模式检测的板子，上电前检查外部上拉，避免进入引导程序。

[usbfs.c](usbfs.c) 使用 48 MHz 内部时钟，沿用 [CH32X035EVT-2.32](https://www.wch.cn/downloads/CH32X035EVT_ZIP.html) 和 [CH643EVT-2.3](https://www.wch.cn/downloads/CH643EVT_ZIP.html) 中 `USB/USBFS/DEVICE/CH372Device` 的引脚配置。启动 USBX 时，初始化线程临时把 PVD 门限设为 4 V，等两个系统节拍后读数，再恢复原门限。这段时间请勿从其他线程修改 PVD。低于门限时选 3.3 V 档，高于门限时选 5 V 档。

[USBFS 寄存器映射](../../../ports/usbx/usbfs/usbfs_regs_x035.h) 按半字读写端点控制和发送长度。EP1～EP3 的等时包上限均为 64 B。中断 45 由 [USBFS_IRQHandler](../../../soc/common/vectors.S) 进入驱动，不占用额外的包间隔定时器。支持的料号见[目标清单](../../../manifests/targets.json)，收发方法见[等时回环示例](../../../examples/USBX/Device/IsoLoopback/README.md)。
