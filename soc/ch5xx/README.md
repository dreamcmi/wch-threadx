<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH585M 和 CH592F USB 设备口的 TMR2 空闲检测与中断绑定。 -->

# CH585M 和 CH592F USB 整包空闲检测

[usb_gap_tmr2.c](usb_gap_tmr2.c) 用 TMR2 检测 EP1 OUT 在整包后是否还有数据。[CH585M](../../boards/single/ch585/README.md) 的 P1 和 P4 分别构建，[CH592F](../../boards/single/ch592/README.md) 只用 USBFS。各镜像都独占 TMR2。ThreadX 默认使用 SysTick，也可选 TMR0、TMR1 或 TMR3。

[向量表](../common/vectors.S)用 `WCH_THREADX_IRQ` 绑定所选设备中断和 TMR2 中断（25）。两者同时挂起时，优先处理 USB。停表和重装时先清零计数，再清除周期标志，避免上一轮中断提前结束新的接收请求。

| 设备口 | 设备中断 | 计时到期入口 | CDC ACM 回显的处理 |
| --- | --- | --- | --- |
| CH592F USBFS | `USB_IRQHandler`（22） | `wch_usbfs_gap_isr()` | 首个 64 B 整包到达且缓冲未满时计时 120 µs，计时期间又收到整包且缓冲未满时重装为 200 µs |
| CH585M P1 USBFS | `USB_IRQHandler`（22） | `wch_usbfs_gap_isr()` | 每收到一个 64 B 整包，若缓冲未满就重新计时 155 µs |
| CH585M P4 USBHS | `USB2_DEVICE_IRQHandler`（37） | `wch_hs_gap_isr()` | 首个 512 B 整包到达且缓冲未满时开始计时，普通回显每隔 40 µs 检查一次 DMA 进度，连续回显每隔 80 µs 检查一次 |

短包和满块立即交付。计时到期时，驱动先核对已确认的数据。如果仍有新整包且缓冲未满，就继续接收。应用按字节流接收数据，不能把空闲间隔当作消息边界或往返时间。

## CH585M 启动时关闭中断嵌套

CH585M 的 USBX 镜像沿用青稞端口的软件压栈。生成[启动代码](../../tools/single/prepare.py)时，除清零 `0x804` 外，还按 CH585EVT-1.9 的 RTOS 启动示例清零 CSR `0xbc1`。若保留裸机示例的 `0xbc1 = 1`，USB 与 TMR2 中断相遇时，空闲线程栈帧中的 `mepc` 可能为 0，导致中断返回后跳到 Flash 入口。
