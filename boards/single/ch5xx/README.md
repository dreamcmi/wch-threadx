<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH57x、CH58x 和 CH595 全速 USB 设备口的引脚、时钟与 DMA。 -->

# CH5xx 全速 USB 设备口

[usbfs.c](usbfs.c) 的 `wch_usbfs_clock_init()` 检查启动时选定的 PLL，配置 USB 引脚和中断优先级。下表按 SDK 分组。具体料号能否构建等时示例，以[目标清单](../../../manifests/targets.json)中的 `usbx_iso` 为准。

| 芯片 | D− / D+ | 系统时钟 | 端点 DMA 寄存器 | 依据 |
| --- | --- | ---: | ---: | --- |
| CH570D/Q、CH572D/Q/R | PA0 / PA1 | 100 MHz | 16 位 | CH572EVT-1.5、[CH572DS1](https://www.wch.cn/downloads/CH572DS1_PDF.html) |
| CH571D/F/R、CH573F/Q/X | PB10 / PB11 | 60 MHz | 16 位 | CH573EVT-2.6、[CH573DS1](https://www.wch.cn/downloads/CH573DS1_PDF.html) |
| CH581M | PB10 / PB11 | 78 MHz | 32 位 | MounRiver Studio 3 的 CH581MRS-1.0.0 模板 |
| CH582F/M、CH583M | PB10 / PB11 或 PB12 / PB13 | 60 MHz | 16 位 | CH583EVT-2.4、[CH583DS1](https://www.wch.cn/downloads/CH583DS1_PDF.html) |
| CH586M/W/X、CH587D/F/M/W | PB10 / PB11 | 80 MHz | 32 位 | CH587EVT-1.3、[CH587DS1](https://www.wch.cn/downloads/CH587DS1_PDF.html) |
| CH595D/F/X | PB10 / PB11 | 80 MHz | 16 位 | CH595EVT-1.1、[CH595DS1](https://www.wch.cn/downloads/CH595DS1_PDF.html) |

默认接板上标为 `UD−`、`UD+` 或 `UDM`、`UDP` 的一组。CH587 的 `U2D−`、`U2D+` 接高速控制器。CH584、CH585 和 CH591、CH592 的板级入口分别见 [ch585](../ch585/README.md) 和 [ch592](../ch592/README.md)。

板上需要 32 MHz 外部晶振。使用 CH587EVT-1.3 的机型还要通过 `SYS_ClkCmd(CLK_USB, ENABLE)` 打开全速控制器的时钟。初始化时清除强制上拉位，等 EP0 就绪后由 [USBFS 驱动](../../../ports/usbx/usbfs/README.md)控制 D+ 上拉。默认中断入口为 `USB_IRQHandler`，编号 22，等时示例不占用 TMR2。

[寄存器映射](../../../ports/usbx/usbfs/usbfs_regs_ch5xx.h)按上表选择 DMA 地址宽度。16 位寄存器仅写入地址低 16 位，提交请求前会检查整个缓冲是否落在可用 SRAM 内。CH571、CH573 的 18 KiB SRAM 从 `0x20003800` 开始，不能直接用 `BA_RAM` 当作可用区起点。

## CH582 和 CH583 的第二路全速口

CH582F、CH582M、CH583M 有两路独立的全速控制器，每份固件选一路。两路都支持 64 B 等时包，分别使用各自的 USB 寄存器和中断。按电路图确认板上插座接到了哪一组引脚。

| `WCH_USBX_FS2` | D− / D+ | 寄存器基址 | 中断 |
| --- | --- | --- | --- |
| `OFF`（默认） | PB10 / PB11（UD− / UD+） | `0x40008000` | `USB_IRQHandler`，22 |
| `ON` | PB12 / PB13（U2D− / U2D+） | `0x40008400` | `USB2_IRQHandler`，23 |

例如在第二路运行[等时回环](../../../examples/USBX/Device/IsoLoopback/README.md)，在仓库根目录执行以下命令。

```powershell
$part = "ch583m"
$out = "build/examples/$part-fs2-loopback"
python tools/fetch.py --target $part --usbx
cmake --preset single-release -B $out -DWCH_TARGET=$part -DWCH_USBX_PORT=FS -DWCH_USBX_FS2=ON -DWCH_EXAMPLE=USBX/Device/IsoLoopback
cmake --build $out
```

切回第一路时把 `WCH_USBX_FS2` 改为 `OFF`，重新生成、编译并烧录。两个端口的 `WCH_USBX_PORT` 都设为 `FS`。
