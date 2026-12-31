<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX 设备栈与控制器端口分工。 -->

# USBX 端口

[共用构建脚本](../../cmake/usbx.cmake)按芯片和所选端口确定控制器 IP。每个镜像只编译表中的一份设备控制器驱动（DCD）。同一 IP 共用端点收发和取消流程。时钟、中断向量和 DMA 内存布局由板级与芯片层配置。

| 控制器 IP | 已适配芯片与端口 | 源文件 |
| --- | --- | --- |
| [USBHS 突发 DMA](usbhs/README.md#h417-p2-突发传输) | CH32H417QEU6 P2、CH32X315MCU6 P1、CH585M P4 | [usbhs_burst_dma.c](usbhs/usbhs_burst_dma.c) |
| [USBHS 乒乓 DMA](usbhs/README.md#v317-p4-双缓冲传输) | CH32V317WCU6 P4 | [usbhs_pingpong_dma.c](usbhs/usbhs_pingpong_dma.c) |
| [USBFS 逐包 DMA](usbfs/README.md) | CH32H417QEU6 P1、CH32V317WCU6 P6、CH585M P1、CH592F | [usbfs_packet_dma.c](usbfs/usbfs_packet_dma.c) |
| [USBHS 单缓冲 DMA](usbhs/README.md#ch565wch569w-的单缓冲-dma) | CH565W、CH569W | [usbhs_ch569.c](usbhs/usbhs_ch569.c) |
| [独立 USBD](usbd/README.md) | V203、V208 的 PA11 / PA12 | [usbd_pma.c](usbd/usbd_pma.c) |

板级代码和示例按端口选择 [wch_usbfs.h](usbfs/wch_usbfs.h) 或 [wch_usbhs.h](usbhs/wch_usbhs.h)。文件名中的 `packet_dma` 表示逐包重装 DMA 地址，`pingpong_dma` 表示交替使用两组 DMA 地址，`burst_dma` 表示突发传输。

## 等时传输

[Audio](../../examples/USBX/Device/Audio/README.md)、[Video](../../examples/USBX/Device/Video/README.md) 和 [IsoLoopback](../../examples/USBX/Device/IsoLoopback/README.md) 可以选用下表中的同 IP 料号。完整型号及端口见 [targets.json](../../manifests/targets.json) 的 `usbx_iso`。板上连接器编号不随芯片通用，换板时先对照原理图核实 DM、DP、晶振和 Type-C 的 CC 电路。

| 系列 | USBFS 的 DM / DP | USBHS 的 DM / DP | 复用条件 |
| --- | --- | --- | --- |
| [H415、H416、H417](https://file.wch.cn/download/file?id=529) | PA11 / PA12 | PB8 / PB9 | 25 MHz HSE。FS 初始化会给 PB3、PB4 配置 CC 下拉。H417WEU6 只开 HS，HS 与调试口复用 |
| [V303、V305、V307、V317](https://file.wch.cn/download/file?id=416) | PA11 / PA12 | PB6 / PB7 | 8 MHz HSE。V303 只开 FS，V305FBP6、V305GBU6 只开 HS。V317TCU 尚未核实引脚 |
| [X305、X315](https://file.wch.cn/download/file?id=565) | — | PD6 / PD7 | 20 MHz HSE。使用 Type-C 时，除 X315MCU6 外需核对板上是否有 Rd |
| [CH584、CH585](https://file.wch.cn/download/file?id=494) | PB10 / PB11 | PB12 / PB13 | 32 MHz 晶振，系统时钟 78 MHz。CH584 只开 FS |
| [CH591、CH592](https://file.wch.cn/download/file?id=438) | PB10 / PB11 | — | 系统时钟 60 MHz。CH592D 的等时镜像不绑定 TMR2 |
| [L103、M103、M030、V203、V208](../../boards/single/usbfs/README.md) | 见封装接线表 | — | V203CCT6 的全速口与 V205 相同。部分型号与调试口共脚，启动时预留 5 秒 |
| [V103](../../boards/single/ch32v103/README.md) | PA11 / PA12 | — | 8 MHz HSE，USBHD 的 EP3 可用单方向长包 |
| [V203、V208 独立 USBD](../../boards/single/usbd/README.md) | PA11 / PA12 | — | 双全速口型号加 `-DWCH_USBX_USBD=ON`。只引出 USBD 的型号自动选用此口。与 CAN 共用分组存储器 |
| [V205](../../boards/single/ch32v205/README.md) | PA11 / PA12 | PB7 / PB6 | 注意高速口的两根数据线与 V307 相反 |
| [V407、V467](../../boards/single/ch32v407/README.md) | — | PA11 / PA12 或 PB6 / PB7 | 默认 USBHS1，支持第二路的封装用 `-DWCH_USBX_HS2=ON` |
| [X033、X035、CH643](../../boards/single/ch32x035/README.md) | PC16 / PC17 | — | 48 MHz HSI，端点控制寄存器按半字读写 |
| [CH564C、CH564Q、CH564L、CH564F](../../boards/single/ch564/README.md) | — | UDM / UDP | CH564C 直接用 20 MHz 外部晶振，其余三款用 25 MHz 外部晶振并保留以太网 PLL 供电 |
| [CH565W、CH569W](../../boards/single/ch569/README.md) | — | USBHS 专用数据线 | 30 MHz 外部晶振，DMA 缓冲放在 RAMX，按 16 字节对齐 |
| [CH570、CH571、CH572、CH573、CH581、CH582、CH583、CH586、CH587、CH595](../../boards/single/ch5xx/README.md) | 见封装接线表 | CH587 的 PB12 / PB13 | 32 MHz 外部晶振。CH582F、CH582M、CH583M 用 `-DWCH_USBX_FS2=ON` 切换到 PB12 / PB13 上的第二个全速口 |

一个请求占一个服务间隔。IN 可以发 0 到最大包长之间的任意字节数，OUT 每次提供一个最大包长的容量，返回后以 `ux_slave_transfer_request_actual_length` 为准。缓冲区首地址按 4 字节对齐，完成或取消前不能复用。两方向并发时各用一个端点号。高速每微帧 2 或 3 次事务的编码会在建端点时被拒绝。

配置示例时，`WCH_EXAMPLE_USBX_ISO` 让 [CMake](../../cmake/usbx.cmake) 给驱动和应用同时定义 `WCH_USBX_ISO`，跳过批量整包快速入口。自定义设备类还需按描述符调整 `UX_SLAVE_REQUEST_DATA_MAX_LENGTH` 和端点缓冲。单包上限取该宏和[全速](usbfs/README.md#等时端点)或[高速](usbhs/README.md#等时端点)硬件上限中的较小值。音视频示例通常设为 512 B，SRAM 不超过 12 KiB 时改为 256 B。

等时端点不支持 HALT。重复选择相同 Alt 保持当前流，改选其他 Alt 时由 USBX 撤销旧请求。取消后 IN 回空包，OUT 保持关闭，直到应用再次提交。示例没有定义跨帧同步事件，`SYNCH_FRAME` 请求会使 EP0 返回 STALL。

## 共用 DCD 代码

各驱动在自己的 `.c` 文件里定义端点表和硬件操作，再引入下列内部头文件。每个镜像只有一份端点表和一个控制线程。

| 内部文件 | 用途 |
| --- | --- |
| [dcd_state.h](dcd_state.h) | EP0 缓冲、总线状态、事件组和控制线程栈 |
| [dcd_transfer.h](dcd_transfer.h) | 分派 USBX 命令，管理端点、同步传输、取消和超时 |
| [dcd_control.h](dcd_control.h) | 处理 EP0 控制传输，由控制线程响应复位、SETUP、挂起和恢复事件 |
| [dcd_requests.h](dcd_requests.h) | 校验标准请求，处理接口和端点状态查询、重复选择接口或配置等情况 |

USBFS 拒绝设备限定符和另一速度配置请求，USBHS 按协商速率选择描述符。

## 构建与接入

| 入口 | 职责 |
| --- | --- |
| [共用构建](../../cmake/usbx.cmake)、[H417](../../cmake/dual/usbx.cmake)、[单核](../../cmake/single/usbx.cmake) | 从[锁定版本](../../manifests/versions.cmake)构建设备栈，复用官方 Generic 处理器端口和 ThreadX 中断保护 |
| [ux_user.h](../../configs/ux_user.h) | 设置 USBX 对象上限、缓冲区归属和 CDC ACM 传输选项，按芯片配置控制线程栈和 DMA 内存区域 |
| [H417 P1](../../soc/ch32h4/usbfs_irq.S)、[H417 P2](../../soc/ch32h4/usbhs_irq.S)、[单核向量](../../soc/common/vectors.S) | H417 绑定所选设备口和 TIM6。V317 绑定 USBHS 或 USBFS，P4 高速 CDC ACM 回显默认另用 TIM2。X315 绑定 USBHS 和 TIM2。CH585M 绑定 USBFS 或 USBHS，CH592F 绑定 USBFS，两者都用 [TMR2](../../soc/ch5xx/usb_gap_tmr2.c) |
| [USBX 示例](../../examples/USBX/README.md) | 提供设备线程、描述符和 USBX 内存池，按所选示例编入设备类 |

每个镜像使用一个控制器。接线、构建和电脑端操作见 [H417 P1](../../docs/usbx.md#h417-p1-全速设备)、[H417 P2](../../docs/usbx.md#h417-p2-高速设备)、[V317](../../docs/usbx.md#v317-移植步骤)、[X315](../../docs/usbx.md#x315-p1-高速-cdc-acm)、[CH585M](../../docs/usbx.md#ch585m-全速和高速-cdc-acm) 和 [CH592F](../../examples/USBX/Device/CdcAcmEcho/README.md#ch592f)。复合设备在同一个高速口提供多个接口。当前范围限于设备模式。
