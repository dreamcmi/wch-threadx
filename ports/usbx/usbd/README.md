<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32V20x 独立 USBD 的控制传输和等时双缓冲。 -->

# USBD 全速设备控制器

CH32V203 和 CH32V208 的独立 USBD 通过 PA11、PA12 收发。先按[板级接线和选项](../../../boards/single/usbd/README.md)核对封装。有两路全速口时，构建等时示例要加 `-DWCH_USBX_PORT=FS -DWCH_USBX_USBD=ON`。PB6、PB7 上的 USBHD 使用[逐包 DMA 驱动](../usbfs/README.md)。

[wch_usbfs.h](wch_usbfs.h) 提供和其他全速设备口相同的启动与中断接口。[usbd_pma.c](usbd_pma.c) 按 [CH32FV2x_V3xRM V2.5](https://file.wch.cn/download/file?id=371) 第 21 章实现控制传输和等时收发。此端口只编入 [Audio](../../../examples/USBX/Device/Audio/README.md)、[Video](../../../examples/USBX/Device/Video/README.md) 和 [IsoLoopback](../../../examples/USBX/Device/IsoLoopback/README.md) 这类只用 EP0 和等时端点的镜像。

## 分组存储器

USBD 与 CAN1 共享 512 B 分组存储器（PMA）和两路中断。下表按逻辑字节地址列出全部分配，运行期间不能启用 CAN1。CPU 从 `0x40006000` 起每隔 4 B 访问一个有效半字。缓冲区描述表中的地址仍按逻辑字节计数。

| PMA 偏移 | 用途 | 容量 |
| --- | --- | ---: |
| 0～31 | EP0～3 缓冲区描述表 | 4 × 8 B |
| 32～95 | EP0 IN | 64 B |
| 96～191 | EP0 OUT 和 SETUP | 96 B |
| 192～319 | 等时 IN 两块发送区 | 2 × 64 B |
| 320～511 | 等时 OUT 两块接收区 | 2 × 96 B |

每包有效数据最多 64 B。接收区按手册 §21.2.2 给 CRC 留 2 B，按 32 B 块向上取整到 96 B。每次收到数据后，驱动核对实际长度，超出请求容量就丢弃整包并返回 `UX_TRANSFER_BUFFER_OVERFLOW`。主机送来的奇数字节短包不会改动应用缓冲区中其余字节。

## 端点和中断

在 USBX 注册完设备类后从线程调用 `wch_usbfs_start()`。板级提供 48 MHz 时钟，驱动准备好 EP0 再启用 D+ 上拉。高、低优先级向量都进入 `wch_usbfs_isr()`。硬件优先报告等时事务，控制请求由[共用控制线程](../README.md#共用-dcd-代码)处理。SETUP 打断旧的控制传输时丢弃旧 IN 完成标志。SET_ADDRESS 要等 IN 状态包发完才写入设备地址。

EP1～3 中可同时选择一个 IN 和一个 OUT，两个方向必须使用不同的编号。IsoLoopback 使用 0x81 和 0x02，Audio 用 0x81。Video 用 0x83，构建时启用 `WCH_USBFS_ISO_SMALL`，每帧图像拆成若干个不超过 64 B 的包。

每次请求只处理一包。IN 按实际请求长度发送，OUT 的请求容量须等于描述符的最大包长。硬件按表 21-3 在两个缓冲区之间切换，数据包固定为 DATA0。驱动根据完成后的 `DTOG_TX` 或 `DTOG_RX` 取出刚用过的缓冲区。等时传输没有握手，端点只在禁用和有效两种状态间切换。IN 完成或取消后两块发送区都回到零长度，OUT 等下一次读请求再启用。

等时 OUT 发生 CRC 错误时，硬件仍可能置位 `CTR_RX`。若接收期间出现 `ISTR.ERR`，驱动丢弃本包并返回 `UX_TRANSFER_ERROR`。该错误位不记录端点号，其他端点同时发生的总线错误也可能导致本包被丢弃。
