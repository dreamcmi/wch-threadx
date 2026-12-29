<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief WCH USBFS 全速设备控制器的启动、端点与传输约定。 -->

# USBFS 全速设备控制器

[wch_usbfs.h](wch_usbfs.h) 声明启动函数、板级时钟回调和中断入口。[usbfs_packet_dma.c](usbfs_packet_dma.c) 为 CH32V317、CH32H417、CH585M 和 CH592F 实现 USBX 设备控制器驱动（DCD）。四款芯片共用逐包 DMA 和中断处理逻辑。控制传输和端点管理见[共用 DCD 代码](../README.md#共用-dcd-代码)。

[usbfs_regs_ch32.h](usbfs_regs_ch32.h) 对应 CH32V317 和 CH32H417，[usbfs_regs_ch5xx.h](usbfs_regs_ch5xx.h) 对应 CH585M 和 CH592F。两份头文件处理寄存器地址、访问宽度、应答位和 SETUP 标识的差异。

| 芯片 | 板级初始化 | 中断绑定 | 寄存器和时序依据 |
| --- | --- | --- | --- |
| CH585M | [P1 引脚和时钟检查](../../../boards/single/ch585/usbfs.c) | [USB 和 TMR2](../../../soc/single/vectors.S) | CH585EVT-1.9 的 `CH585SFR.h` 和 `MSC_U-Disk_FS` |
| CH592F | [PB10、PB11 和时钟检查](../../../boards/single/ch592/usbfs.c) | [USB 和 TMR2](../../../soc/single/vectors.S) | CH592EVT-1.9 的 `CH592SFR.h`、`CH59x_usbdev.c` 和 `USB/Device/COM` |
| CH32V317 | [P6 时钟](../../../boards/single/ch32v317/usbfs.c) | [单核向量](../../../soc/single/vectors.S) | 《CH32FV2x_V3x 参考手册》第 23 章、[CH32V307EVT-3.22](https://www.wch.cn/downloads/CH32V307EVT_ZIP.html) 的 `SimulateCDC` 和 `CH372Device_Double_Buffering` |
| CH32H417 | [P1 受电端下拉与时钟](../../../boards/dual/usbfs.c) | [V3F USBFS 和 TIM6 向量](../../../soc/dual/usbfs_irq.S) | 《CH32H417 参考手册》第 26 章、CH32H417EVT-1.81 的 `USBFS/DEVICE/SimulateCDC` 和 `CH372Device` |

## 接入

为 USBFS 设备栈和应用定义 `WCH_USBX_FS`。[H417 构建](../../../cmake/dual/usbx.cmake)另定义 `WCH_USBX_H417`，[单核构建](../../../cmake/single/usbx.cmake)为 CH585M 和 CH592F 分别定义 `WCH_USBX_CH585` 和 `WCH_USBX_CH592`。这三个目标都用 `WCH_USBFS_RX_GAP` 开启整包空闲检测。

1. 在线程里调用 [ux_example_stack_start()](../../../examples/USBX/common/ux_example_common.c) 初始化 USBX 内存池和设备框架，注册设备类后调用 `ux_example_dcd_start()`。全速配置下该函数调用 `wch_usbfs_start()`。
2. 板级回调 `wch_usbfs_clock_init()` 按芯片配置或核对 USBFS 时钟，设置引脚和中断优先级。驱动复位协议引擎后通过 ThreadX 睡眠等待，准备 EP0 后才开启中断、内部上拉和物理端口。复位过程中保持共享时钟运行。
3. 统一中断入口调用 `wch_usbfs_isr()`。USBFS 通过同一个传输中断上报 SETUP、IN 和 OUT。CH585M 和 CH592F 用 `RB_UIS_SETUP_ACT` 识别 SETUP，H417 和 V317 按令牌区分。SETUP 和控制写数据暂存在独立缓冲区，由优先级 3 的控制线程调用 USBX。控制读按 64 B 分包，SET_ADDRESS 在状态包成功发出后生效。

USBFS 只使用全速设备框架。设备限定符和另一速度配置请求（描述符类型 6 和 7）返回 STALL。重复选择当前配置时撤销并重建全部接口。重复选择当前备用设置时只取消该接口的在途请求，清除其端点 HALT 并恢复 DATA0。查询端点状态时校验完整地址和方向。

## 端点和 DMA

| 示例地址 | 用途 | 最大包长 |
| --- | --- | --- |
| EP0 | 控制传输。[公共配置](../../../configs/ux_device_common.h)将数据阶段的容量设为 256 B，[构建脚本](../../../cmake/usbx.cmake)可按示例调整 | 64 B |
| 0x01 | 批量 OUT，主机写入 | 64 B |
| 0x82 | 批量 IN，主机读取 | 64 B |
| 0x83 | CDC ACM 预留的中断 IN | 16 B |

USBFS 每个端点号只有一个 DMA 基址。双缓冲模式要求两块相邻的 64 B 区域，由 DATA 位选择。驱动使用单缓冲模式，逐包把基址直接指向应用数据。这样，前一个请求以 DATA0 结束时，下一个请求可以从新缓冲区首地址发送或接收 DATA1。成功事务后由软件翻转 DATA 位，OUT 同步位不匹配时丢弃重传包。更新下一包的 DMA 地址、长度和响应后才清除中断标志，解除 `INT_BUSY`。

- 每个数据端点号只允许一个方向、一个同步请求。缓冲区须位于 DMA 可访问的 SRAM，按 4 字节对齐。OUT 容量必须是 64 B 的非零整数倍。IN 允许短尾包，按 USBX 请求追加零长度包。完成或取消前不得复用缓冲区。
- 示例的收发线程使用抢占阈值 3，避免在查找端点和提交请求之间被控制线程拆除接口。更改线程优先级时要一并核对阈值。
- 超时、暂停或取消时，先等待协议引擎空闲并切换到 NAK，再次确认在途事务已结束。已确认但尚未进中断的包计入实际长度。总线复位会立即禁用数据端点，再由控制线程撤销类和挂起请求。
- 若协议引擎持续忙，驱动禁用 USBFS 端口和 DMA，强制复位并读回确认。控制线程撤销旧连接，等待 600 ms 后重新连接。若无法确认 DMA 已停止，驱动以 `WCH_FAULT_USBFS_DMA` 停机，防止应用复用仍由硬件持有的缓冲区。

当前支持设备控制、批量和中断传输，H417 P1 另有下述等时 IN 路径。未实现等时 OUT、远程唤醒、同号双向数据端点或 USB Host。

## CH585M P1 和 CH592F 的单缓冲传输

两款芯片共用[寄存器映射](usbfs_regs_ch5xx.h)。相邻端点的 DMA 地址寄存器都相隔 4 字节，CH585M 按 32 位访问，CH592F 按 16 位访问。CH592F 只写入地址低 16 位。为避免 DMA 访问错误的缓冲区，驱动先检查整个数据缓冲区是否位于片内 SRAM。

每个端点的 IN 和 OUT 共用一个控制字节。写 EP0 某一方向的应答和 DATA 位时，驱动保留另一方向的状态。若 SETUP 与上一笔数据端点事务同时挂起，先结算数据端点，再处理新的控制请求。

[CH585M](../../../examples/USBX/Device/CdcAcmEcho/README.md#ch585m) 和 [CH592F](../../../examples/USBX/Device/CdcAcmEcho/README.md#ch592f) 的 CDC ACM 回显都通过 ThreadX 统一入口处理 USB 和 [TMR2](../../../soc/single/usb_gap_tmr.c) 中断，不启用 H417 的快速入口和等时 IN。EP1 OUT 收到 64 B 整包且读请求尚未收满时，驱动重启 TMR2。CH585M 每次等待 155 µs。CH592F 首次启动计时器时等待 120 µs，连续收到整包时每次等待 200 µs。计时到期且没有新包时，按实际接收长度完成请求。

## 等时 IN

[H417 构建](../../../cmake/dual/usbx.cmake)只在 P1 的 Audio 和 Video 示例定义 `WCH_USBFS_ISO_IN`，并关闭批量整包快速入口。等时和批量端点分属不同镜像。

| 示例 | 数据端点 | 描述符包长 | 每毫秒实际负载 |
| --- | --- | ---: | ---: |
| [Audio](../../../examples/USBX/Device/Audio/README.md) | 0x81 | 64 B | 32 B |
| [Video](../../../examples/USBX/Device/Video/README.md) | 0x83 | 256 B | 194 B |

按 [CH32H417 参考手册](https://www.wch.cn/downloads/CH32H417RM_PDF.html)第 26 章和 CH32H417EVT-1.81 的 `ch32h417_usb.h`，EP1、EP2 限 64 B，EP3 的等时包可用 10 位发送长度。每笔请求只接收一个包长以内的数据，固定 DATA0，使用 `USBFS_UEP_T_RES_NONE` 发送后无需 ACK。每个 IN 完成时先把端点切换到空包，再解除 `INT_BUSY` 并归还缓冲区。下一次提交前，关中断暂停该端点并结清前一空包的完成标志。重复选择同一 Alt 时保留当前等时流，改回 Alt 0 时由 USBX 取消请求并撤销端点。

## H417 的满包回显

H417 使用 V3F 单核，控制线程栈为 4096 B。EP1、EP2 的发送长度寄存器按字节访问，EP3 按半字访问。EP1 OUT 的读请求可设置为 `UX_WAIT_FOREVER`，没有数据时线程阻塞，计时器停止。V317 保留原有的 USBX 请求超时处理，不占用 TIM6。

- EP1 收到短包、零长度包或收满请求时立即完成。收到 64 B 整包但仍有剩余空间时，先把下一包交给 DMA，再重启 [TIM6 单次计时](../../../soc/dual/usbfs.c)。TIM6 由 USBFS 独占，ThreadX 节拍须使用其他时基。
- 包间空闲达到 155 µs 时，`wch_usbfs_gap_isr()` 通过统一中断入口暂停 EP1，结算已被硬件确认的在途包。若又收到一个满包且还有空间，就继续接收。否则按实际长度完成。应用应按字节流处理数据，不能把空闲间隔视为上层消息边界。
- 可选的 `WCH_USBFS_FAST_IRQ` 只用于纯 M 态。汇编入口在关中断期间保存调用者现场后执行 `wch_usbfs_try_advance()`。仅当 EP1 OUT 或 EP2 IN 的当前整包已确认，且下一包仍有 64 B 空间时，才直接续传。该路径不调用内核。返回 0 时，汇编入口仍须保存完整现场并进入 `wch_usbfs_isr()`，由常规路径处理末包、控制请求、异常和线程唤醒。Debug、无优化或开启事件追踪的构建统一走常规入口。
