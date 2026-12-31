<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief WCH USBFS 全速设备控制器的启动、端点与传输约定。 -->

# USBFS 全速设备控制器

[wch_usbfs.h](wch_usbfs.h) 声明启动函数、板级时钟回调和中断入口。[usbfs_packet_dma.c](usbfs_packet_dma.c) 实现 USBX 设备控制器驱动（DCD），各系列共用逐包 DMA 和中断处理逻辑。等时示例可选的具体料号和端口由[目标清单](../../../manifests/targets.json)中的 `usbx_iso` 表决定。控制传输和端点管理见[共用 DCD 代码](../README.md#共用-dcd-代码)。

寄存器映射按控制器分为 [CH32H4、V2、V3、L103、M103 和 M030](usbfs_regs_ch32.h)、[CH32X033、X035 和 CH643](usbfs_regs_x035.h)、[CH5xx 和 CH32V103](usbfs_regs_ch5xx.h) 三组。各组分别处理寄存器地址、访问宽度、应答位和 SETUP 标识。完整接线见[等时传输端口表](../README.md#等时传输)，下表列出原有回显预设的代表板。

| 芯片 | 板级初始化 | 中断绑定 | 寄存器和时序依据 |
| --- | --- | --- | --- |
| CH585M | [P1 引脚和时钟检查](../../../boards/single/ch585/usbfs.c) | [USB 和 TMR2](../../../soc/common/vectors.S) | CH585EVT-1.9 的 `CH585SFR.h` 和 `MSC_U-Disk_FS` |
| CH592F | [PB10、PB11 和时钟检查](../../../boards/single/ch592/usbfs.c) | [USB 和 TMR2](../../../soc/common/vectors.S) | CH592EVT-1.9 的 `CH592SFR.h`、`CH59x_usbdev.c` 和 `USB/Device/COM` |
| CH32V317 | [P6 时钟](../../../boards/single/ch32v317/usbfs.c) | [单核向量](../../../soc/common/vectors.S) | 《CH32FV2x_V3x 参考手册》第 23 章、[CH32V307EVT-3.22](https://www.wch.cn/downloads/CH32V307EVT_ZIP.html) 的 `SimulateCDC` 和 `CH372Device_Double_Buffering` |
| CH32H417 | [P1 受电端下拉与时钟](../../../boards/dual/usbfs.c) | [V3F USBFS 和 TIM6 向量](../../../soc/ch32h4/usbfs_irq.S) | 《CH32H417 参考手册》第 26 章、CH32H417EVT-1.81 的 `USBFS/DEVICE/SimulateCDC` 和 `CH372Device` |

## 接入

配置时选 `-DWCH_USBX_PORT=FS`。[H4 构建](../../../cmake/dual/usbx.cmake)和[单核构建](../../../cmake/single/usbx.cmake)为设备栈和应用定义 `WCH_USBX_FS`，并按目标选择寄存器映射、板级时钟和中断。批量端点可用 `WCH_USBFS_RX_GAP` 检测整包后的空闲间隔。等时收发不依赖该选项，CH592D 等时示例无需启用 TMR2。

- [V103](../../../boards/single/ch32v103/README.md) 的 USBHD 使用 PA11、PA12，主 PLL 为 72 MHz，USB 时钟为 48 MHz。
- [V203、V208、V205、L103、M103 和 M030](../../../boards/single/usbfs/README.md) 须按封装核对引脚。V203、V208 的 USBHD 使用 PB6、PB7。PA11、PA12 上的[独立 USBD](../usbd/README.md)使用专用分组存储器。V203CCT6 按 V205 选择全速口。
- [CH582F、CH582M 和 CH583M](../../../boards/single/ch5xx/README.md#ch582-和-ch583-的第二路全速口) 默认用 PB10、PB11。第二路加 `-DWCH_USBX_FS2=ON`，改接 PB12、PB13。两路都是全速口，每份固件只启用一路。

1. 在线程里调用 [ux_example_stack_start()](../../../examples/USBX/common/ux_example_common.c) 初始化 USBX 内存池和设备框架，注册设备类后调用 `ux_example_dcd_start()`。全速配置下该函数调用 `wch_usbfs_start()`。
2. 板级回调 `wch_usbfs_clock_init()` 按芯片配置或核对 USBFS 时钟，设置引脚和中断优先级。驱动复位协议引擎后通过 ThreadX 睡眠等待，准备 EP0 后才开启中断、内部上拉和物理端口。复位过程中保持共享时钟运行。
3. 统一中断入口调用 `wch_usbfs_isr()`。USBFS 通过同一个传输中断上报 SETUP、IN 和 OUT。CH5xx 用 `RB_UIS_SETUP_ACT` 识别 SETUP，V103 等其余控制器按令牌区分。SETUP 和控制写数据暂存在独立缓冲区，由优先级 3 的控制线程调用 USBX。控制读按 64 B 分包，SET_ADDRESS 在状态包成功发出后生效。

USBFS 只使用全速设备框架。设备限定符和另一速度配置请求（描述符类型 6 和 7）返回 STALL。重复选择当前配置时撤销并重建全部接口。重复选择当前备用设置时，取消该接口的批量和中断请求，清除这些端点的 HALT 并恢复 DATA0，等时流继续运行。查询端点状态时校验完整地址和方向。

## 端点和 DMA

| 示例地址 | 用途 | 最大包长 |
| --- | --- | --- |
| EP0 | 控制传输。[公共配置](../../../configs/ux_user.h)将数据阶段的容量设为 256 B，[构建脚本](../../../cmake/usbx.cmake)可按示例调整 | 64 B |
| 0x01 | 批量 OUT，主机写入 | 64 B |
| 0x82 | 批量 IN，主机读取 | 64 B |
| 0x83 | CDC ACM 预留的中断 IN | 16 B |

USBFS 每个端点号只有一个 DMA 基址。驱动使用单缓冲模式。EP1、EP2、EP3 每个编号只能选一个方向，同时只能挂一个请求。缓冲区须位于 DMA 可访问的 SRAM，按 4 字节对齐。完成或取消前不得复用缓冲区。

批量和中断端点逐包把 DMA 基址指向应用数据。前一个请求以 DATA0 结束时，下一个请求可以从新缓冲区首地址发送或接收 DATA1。成功事务后由软件翻转 DATA 位，OUT 同步位不匹配时丢弃重传包。更新下一包的 DMA 地址、长度和响应后才清除中断标志，解除 `INT_BUSY`。

- 批量和中断 OUT 容量必须是 64 B 的非零整数倍。IN 允许短尾包，按 USBX 请求追加零长度包。
- 示例的收发线程使用抢占阈值 3，避免在查找端点和提交请求之间被控制线程拆除接口。更改线程优先级时要一并核对阈值。
- 超时、暂停或取消时，先等待协议引擎空闲并切换到 NAK，再次确认在途事务已结束。已确认但尚未进中断的包计入实际长度。总线复位会立即禁用数据端点，再由控制线程撤销类和挂起请求。
- 若协议引擎持续忙，驱动禁用 USBFS 端口和 DMA，强制复位并读回确认。控制线程撤销旧连接，等待 600 ms 后重新连接。若无法确认 DMA 已停止，驱动以 `WCH_FAULT_USBFS_DMA` 停机，防止应用复用仍由硬件持有的缓冲区。

等时端点按下文的[等时 IN](#等时-in) 和[等时 OUT](#等时-out) 规则处理。未实现远程唤醒、同号双向数据端点或 USB Host。

## CH585M P1 和 CH592F 的单缓冲传输

两款芯片共用[寄存器映射](usbfs_regs_ch5xx.h)。相邻端点的 DMA 地址寄存器都相隔 4 字节，CH585M 按 32 位访问，CH592F 按 16 位访问。CH592F 只写入地址低 16 位。为避免 DMA 访问错误的缓冲区，驱动先检查整个数据缓冲区是否位于片内 SRAM。

每个端点的 IN 和 OUT 共用一个控制字节。写 EP0 某一方向的应答和 DATA 位时，驱动保留另一方向的状态。若 SETUP 与上一笔数据端点事务同时挂起，先结算数据端点，再处理新的控制请求。

[CH585M](../../../examples/USBX/Device/CdcAcmEcho/README.md#ch585m) 和 [CH592F](../../../examples/USBX/Device/CdcAcmEcho/README.md#ch592f) 的 CDC ACM 回显都通过 ThreadX 统一入口处理 USB 和 [TMR2](../../../soc/ch5xx/usb_gap_tmr2.c) 中断，不启用 H417 的快速入口。EP1 OUT 收到 64 B 整包且读请求尚未收满时，驱动重启 TMR2。CH585M 每次等待 155 µs。CH592F 首次启动计时器时等待 120 µs，连续收到整包时每次等待 200 µs。计时到期且没有新包时，按实际接收长度完成请求。

## 等时端点

[共用构建脚本](../../../cmake/usbx.cmake)为 Audio、Video 和 IsoLoopback 定义 `WCH_USBX_ISO`。全速等时端点固定使用 DATA0，收发响应位都设成 `01`，总线上不传握手包。CH5xx 和 V103 的头文件将此编码命名为 `RES_TOUT`，其余控制器使用 `RES_NONE`。

| 全速控制器 | EP1、EP2 每包上限 | EP3 每包上限 | 手册或板级说明 |
| --- | ---: | ---: | --- |
| CH32H4 | 64 B | 1023 B | [CH32H417RM](https://www.wch.cn/downloads/CH32H417RM_PDF.html) §26.2.2 |
| CH32V103 | 64 B | 1023 B | [CH32xRM V2.0](https://file.wch.cn/download/file?id=328) 表 21-6 前的等时模式说明 |
| CH32V203 / V205 / V208、L103 / M103 / M030 | 64 B | 1023 B | [单核 CH32 的 USBFS 设备口](../../../boards/single/usbfs/README.md) |
| CH32V303 / V305 / V307 / V317 | 64 B | 1023 B | [CH32FV2x_V3xRM](https://www.wch.cn/downloads/CH32FV2x_V3xRM_PDF.html) §23.2.2 |
| CH32X033 / X035、CH643 | 64 B | 64 B | [X035 寄存器和引脚](../../../boards/single/ch32x035/README.md) |
| CH570～573、CH581～583、CH586 / CH587、CH595 | 64 B | 64 B | [CH5xx 全速设备口](../../../boards/single/ch5xx/README.md) |
| CH584 / CH585 | 64 B | 64 B | [CH585DS1](https://www.wch.cn/downloads/CH585DS1_PDF.html) §17.2.2 |
| CH591 / CH592 | 64 B | 64 B | [CH592DS1](https://www.wch.cn/downloads/CH592DS1_PDF.html) §17.2.2 |

表中列出硬件上限。EP3 只有在单方向、单缓冲时才能用长包。SRAM 不超过 10 KiB 的目标只开放 EP3 IN，OUT 可用 EP1 或 EP2。描述符的 `wMaxPacketSize` 还要小于或等于 `UX_SLAVE_REQUEST_DATA_MAX_LENGTH`。每次请求只传一个包，不支持多事务。全速 `bInterval` 取 1～16，主机每隔 `2^(bInterval - 1)` ms 发起一次事务。三个示例都取 1。

等时端点没有 HALT 状态，也不用整包空闲计时。重复选择同一 Alt 时保留当前等时流，改回 Alt 0 时由 USBX 取消请求并撤销端点。提交新请求前，驱动在关中断期间暂停该方向，结清上一周期的完成标志，避免迟到的中断唤醒本次请求。

## 等时 IN

请求长度可从 0 到描述符最大包长。发送整包时不要要求 USBX 追加结束空包。每个 IN 完成后，驱动先把发送长度置零再解除 `INT_BUSY`。若下个周期还没有新数据，主机只会读到空包。取消请求后也会恢复这个状态。

| 示例 | 数据端点 | 描述符包长 | 每毫秒实际负载 |
| --- | --- | ---: | ---: |
| [Audio](../../../examples/USBX/Device/Audio/README.md) | 0x81 | 64 B | 32 B |
| [Video](../../../examples/USBX/Device/Video/README.md)，EP3 支持长包 | 0x83 | 256 B | 194 B |
| Video，EP3 限 64 B | 0x83 | 64 B | 38 或 42 B |
| [IsoLoopback 等时回显](../../../examples/USBX/Device/IsoLoopback/README.md) | 0x81 | 64 B | 按收到的数据回送 |

EP3 限 64 B 时，构建脚本定义 `WCH_USBFS_ISO_SMALL`。Video 保留 160 × 120 分辨率，帧率从 5 fps 降至 1 fps，使每个包都能放入 64 B。

## 等时 OUT

读请求的容量须等于描述符最大包长。以 [IsoLoopback](../../../examples/USBX/Device/IsoLoopback/example.c) 为例，主机写 0x02，设备每次提交 64 B 的接收请求，按 `ux_slave_transfer_request_actual_length` 取出这一包。短包、空包和整包都会立即完成，不拼接下一帧。没有读请求时关闭该方向，错过的帧不会补发。

USBFS 不能为每个端点设置硬件接收上限。驱动按各端点硬件上限分配暂存区，另留 2 B 并向上对齐到 4 B。EP1 和 EP2 合计占 136 B。加上 EP3 后，支持长包的控制器共占 1164 B，EP3 限 64 B 的共占 204 B。SRAM 不超过 10 KiB 时省去 EP3 接收区。

中断里先核对 OUT 令牌和 DATA0，再按 `RX_LEN` 复制有效数据。若超过请求容量，整包丢弃，实际长度为零，返回 `UX_TRANSFER_BUFFER_OVERFLOW`。

## H417 的满包回显

H417 使用 V3F 单核，控制线程栈为 4096 B。EP1、EP2 的发送长度寄存器按字节访问，EP3 按半字访问。EP1 OUT 的读请求可设置为 `UX_WAIT_FOREVER`，没有数据时线程阻塞，计时器停止。V317 保留原有的 USBX 请求超时处理，不占用 TIM6。

- EP1 收到短包、零长度包或收满请求时立即完成。收到 64 B 整包但仍有剩余空间时，先把下一包交给 DMA，再重启 [TIM6 单次计时](../../../soc/ch32h4/usbfs_gap.c)。TIM6 由 USBFS 独占，ThreadX 节拍须使用其他时基。
- 包间空闲达到 155 µs 时，`wch_usbfs_gap_isr()` 通过统一中断入口暂停 EP1，结算已被硬件确认的在途包。若又收到一个满包且还有空间，就继续接收。否则按实际长度完成。应用应按字节流处理数据，不能把空闲间隔视为上层消息边界。
- 可选的 `WCH_USBFS_FAST_IRQ` 只用于纯 M 态。汇编入口在关中断期间保存调用者现场后执行 `wch_usbfs_try_advance()`。仅当 EP1 OUT 或 EP2 IN 的当前整包已确认，且下一包仍有 64 B 空间时，才直接续传。该路径不调用内核。返回 0 时，汇编入口仍须保存完整现场并进入 `wch_usbfs_isr()`，由常规路径处理末包、控制请求、异常和线程唤醒。Debug、无优化或开启事件追踪的构建统一走常规入口。
