<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH565W、CH569W 的 USB2.0 设备口、时钟和 RAMX。 -->

# CH565W、CH569W 高速 USB 设备口

使用 USB2.0 的 **UD+、UD−** 连接主机。两款芯片的 1 脚是 D+，2 脚是 D−。板上需要 30 MHz 外部晶振或外部时钟，接线前先核对 V33USB、V12USB 供电。此处只启动 USB2.0 设备控制器，不使用超速差分对。

## 构建和接线

以下命令在仓库根目录执行。用 CH565W 时把目标和构建目录中的 `ch569w` 都换成 `ch565w`。

```powershell
cmake --preset single-release -B build/examples/ch569w-iso -DWCH_TARGET=ch569w -DWCH_USBX_PORT=HS -DWCH_EXAMPLE=USBX/Device/IsoLoopback
cmake --build build/examples/ch569w-iso
```

烧录后按 [IsoLoopback](../../../examples/USBX/Device/IsoLoopback/README.md) 的步骤操作，检查主机实际协商的速率和回传数据。设备驱动仅接入 EP0 控制传输及单事务等时收发。型号资源表只列出 CH565W 和 CH569W，本配置不适用于 CH565M。

## 时钟和缓冲区

- [usbhs.c](usbhs.c) 的 `wch_usbhs_clock_init()` 检查 USBHS 时钟、电源和系统分频。PHY 提供 60 MHz 给 USB2.0，并输出 480 MHz 给系统，六分频后为 80 MHz。驱动配置 EP0 后开放 `USBHS_IRQHandler`，中断号为 25。内核运行后不要使用原厂 `mDelayuS`、`mDelaymS` 等 SysTick 延时函数。
- [USBHS 驱动](../../../ports/usbx/usbhs/usbhs_ch569.c) 的 EP0 和等时缓冲放在 `.usb_dma` 段，按 16 字节对齐。高速外设只能访问 RAMX。所有 `USER_MEM` 配置都有 `0x20020000` 开始的前 32 KiB，工程只使用这部分，不修改配置字。普通 RAMS 中的应用缓冲由驱动中转。

引脚、时钟和内存布局见 [CH569DS1 V1.3](https://file.wch.cn/download/file?id=329) 第 1、2、3 章，USBHS 设备寄存器见第 13 章。
