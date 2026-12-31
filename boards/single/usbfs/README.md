<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核 CH32 全速设备口的接线、时钟与调试口复用。 -->

# 单核 CH32 的 USBFS 设备口

[usbfs.c](usbfs.c) 提供 `wch_usbfs_clock_init()`，由 [USBFS 设备驱动](../../../ports/usbx/usbfs/README.md) 在初始化线程中调用。启动代码先设置系统时钟，板级回调检查主 PLL 和实际主频，选择 USBFS 的 48 MHz 时钟。驱动准备好 EP0 后才启用中断和 D+ 上拉。

## 接线和时钟

按完整料号核对[目标清单](../../../manifests/targets.json)中的 `usbx_iso`。下表的 DM 接 USB D−，DP 接 USB D+。设备和主机要共地。引脚列按芯片手册标识，板子上的连接器编号需看原理图。

| 芯片 | DM | DP | 系统时钟 | USBFS 时钟 |
| --- | --- | --- | --- | --- |
| [CH32V203](https://www.wch.cn/downloads/CH32V203DS0_PDF.html) F8P6、G8R6 | PB6 | PB7 | HSI，96 MHz | 主 PLL / 2 |
| CH32V203 D6 其余已登记封装 | PB6 | PB7 | 8 MHz HSE，96 MHz | 主 PLL / 2 |
| CH32V203RBT6、[CH32V208](https://www.wch.cn/downloads/CH32V208DS0_PDF.html) | PB6 | PB7 | 32 MHz HSE，96 MHz | 主 PLL / 2 |
| [CH32V205、CH32V203CCT6](https://www.wch.cn/downloads/CH32V205DS0_PDF.html) | PA11 | PA12 | 8 MHz HSE，192 MHz | 主 PLL / 4 |
| [CH32L103、CH32M103](https://www.wch.cn/downloads/CH32L103DS0_PDF.html) | PA11 | PA12 | HSI，96 MHz | 主 PLL / 2 |
| [CH32M030 C8、G8、K8](https://www.wch.cn/downloads/CH32M030DS0_PDF.html) 及 [C9、K9](https://www.wch.cn/downloads/CH32M030DS2_PDF.html) | PB1 | PB0 | HSI，72 MHz | 144 MHz 主 PLL / 3 |

CH32V20xEVT-2.52 对应的 USBHD 在 SDK 里叫 USBFS。该控制器走 PB6、PB7。若要接 PA11、PA12，请改选[独立 USBD](../usbd/README.md)。CH32V203CCT6 使用 CH32V205EVT-1.52，走表中 V205 那一行。CH32V203 的 F6P6、F8U6、G6U6、K8T6 按数据手册表 2-1 只有 USBD，构建时会自动选用。

CH32L103EVT-2.22 和 CH32M030EVT-1.72 的 `USBFS/DEVICE/SimulateCDC` 都使用 HSI。使用内部振荡器时，应在实际供电和工作温度范围内复核枚举和连续传输。使用外部晶振时，先确认板上晶振频率与表中一致。

## USB 和调试口共脚

[单核构建](../../../cmake/single/usbx.cmake) 按清单的 `usbx_shared_sdi` 为以下封装定义 `WCH_USBFS_SHARED_SDI`。

| 料号 | 与调试口共用的信号 |
| --- | --- |
| CH32V203F8P6 | PB6 与 PA13 共脚，PB7 与 PA14 共脚 |
| CH32L103F8U6、CH32M103G8R6 | PA11 与 PA13 共脚，PA12 与 PA14 共脚 |
| CH32L103G8R6 | PA12 与 PA13 共脚 |

烧录时拔下设备口 USB，接好调试器。校验完成后先断开调试线，再接 USB 数据线并复位。初始化线程等待 5 秒，再将 PA13、PA14 设成浮空输入并关闭 SDI。这段时间内可以重新连接调试器。要再次烧录，先拔 USB 设备线，接回调试线，按复位并在窗口内连接。

## 驱动入口

四套 SDK 的向量名均为 `USBFS_IRQHandler`，M030 的中断号为 45，其他三套为 59。板级代码只设置优先级，统一中断入口转到 `wch_usbfs_isr()`。等时端点的方向、包长和收发约束见 [USBFS 等时端点](../../../ports/usbx/usbfs/README.md#等时端点)。
