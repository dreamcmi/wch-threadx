<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief WCH USBHS 设备控制器驱动的初始化、端点和 DMA 约定。 -->

# USBHS 设备控制器

[wch_usbhs.h](wch_usbhs.h) 声明驱动入口、板级时钟和中断回调。[构建脚本](../../../cmake/usbx.cmake)为高速口定义 `WCH_USBX_HS`，并按控制器选择 DMA 模式。各端点独立上报 DONE 的控制器用 `WCH_USBHS_BURST`，乒乓缓冲控制器用 `WCH_USBHS_PINGPONG`，两者互斥。启用整包空闲检测时另定义 `WCH_USBHS_RX_GAP`。

[usbhs_common.h](usbhs_common.h) 负责启动控制器、配置整包空闲检测和收发 EP0 数据，突发 DMA 和双缓冲 DMA 驱动共用这段代码。USBX 命令分派、控制线程和标准请求处理见[共用 DCD 代码](../README.md#共用-dcd-代码)。

销毁数据端点时，驱动先让 USBX 取消在途请求并唤醒等待线程，再关闭硬件端点、解除映射。

| 设备口 | 寄存器和数据传输 | 板级时钟 | 中断向量 |
| --- | --- | --- | --- |
| CH32H417 P2 | [端点 DONE 与突发 DMA](usbhs_burst_dma.c) | [PB8、PB9 与 USBHS PLL](../../../boards/dual/usbhs.c) | [USBHS、TIM6](../../../soc/ch32h4/usbhs_irq.S) |
| CH32V317 P4 | [乒乓 DMA](usbhs_pingpong_dma.c) | [PHY](../../../boards/single/ch32v317/usbhs.c) | [USBHS](../../../soc/common/vectors.S)、[CDC ACM 回显用的 TIM2](../../../soc/ch32v317/README.md) |
| CH585M P4 | [端点 DONE 与突发 DMA](usbhs_burst_dma.c) | [PB12、PB13 与 USBHS PLL](../../../boards/single/ch585/usbhs.c) | [USB2_DEVICE、TMR2](../../../soc/ch5xx/README.md) |
| CH32X315 P1 | [端点 DONE 与突发 DMA](usbhs_burst_dma.c) | [UTMI 和 USBHS](../../../boards/single/ch32x315/usbhs.c) | [USBHS、TIM2](../../../soc/common/vectors.S) |
| CH32V205 | [端点 DONE 与突发 DMA](usbhs_burst_dma.c) | [PB7、PB6](../../../boards/single/ch32v205/README.md) | [USBHS](../../../soc/common/vectors.S) |
| CH32V407、CH32V467 | [端点 DONE 与突发 DMA](usbhs_burst_dma.c) | [按封装和接线选择高速口](../../../boards/single/ch32v407/README.md) | [USBHS1 或 USBHS2](../../../soc/common/vectors.S) |
| CH587 | [USB2 寄存器](usbhs_regs_ch585.h) | [PB12、PB13](../../../boards/single/ch585/README.md#ch587-高速口) | [USB2_DEVICE](../../../soc/common/vectors.S) |
| CH564 | [设备寄存器](usbhs_regs_ch564.h) | [USBHS 时钟](../../../boards/single/ch564/usbhs.c) | [高速设备中断](../../../soc/common/vectors.S) |
| CH565W、CH569W | [单缓冲 DMA](usbhs_ch569.c) | [30 MHz 晶振与 RAMX](../../../boards/single/ch569/README.md) | [USBHS](../../../soc/common/vectors.S) |

## 启动和枚举

1. 在线程中依次调用 `ux_system_initialize`、`ux_device_stack_initialize`，注册一个设备类，再调用一次 `wch_usbhs_start()`。设备栈、描述符、参数和 DMA 缓冲在运行期间必须保持有效。
2. 板级回调接通 PHY 时钟。控制器复位后先准备 EP0，再使能中断和上拉。复位等待使用 ThreadX 睡眠，系统节拍使用 SysTick 时禁止调用原厂 SysTick 延时函数。
3. 各芯片的中断入口调用 `wch_usbhs_isr()` 处理控制事务和传输完成。EP0 的 SETUP 和控制写数据先保存在独立缓冲中，优先级 3 的控制线程按实际协商速度选择框架并分派给 USBX。控制读可分多个 64 B 包，SET_ADDRESS 在状态阶段成功后才生效。
4. 总线复位先停数据端点，再由控制线程调用 `ux_device_stack_disconnect()`，撤销类实例和在途传输。新 SETUP 和复位会使旧响应失效。挂起不等于拔线。若应用要主动断开再连接，需按 EVT 重新复位 SIE、恢复 PHY 和 EP0，再打开上拉。V317 高速连接下只切换 `USBHS_UC_DEV_PU_EN` 可能无法重新枚举。

控制线程补齐 USBX v6.5.2 的几项标准请求处理。重复选择当前配置会重建所有接口。重复选择相同的备用设置时，等时流保持运行，该接口的非等时端点会取消在途请求、清除 HALT 并把数据切换位复位到 DATA0。查询已配置接口的状态返回两个零字节，查询端点状态时校验完整地址和方向。类型 7 的描述符始终描述另一种速度。全速连接时，由控制线程在同步分派期间选用高速描述符，返回前恢复原框架。

## 等时端点

同一控制器的等时和批量端点使用不同的收发流程。等时请求每个服务间隔只处理一个 DATA0 包，高速上限 1024 B，回落全速后上限 1023 B。端点的 `bInterval` 取 1～16，间隔为 `2^(bInterval - 1)` 个微帧（高速）或帧（全速）。[IsoLoopback](../../../examples/USBX/Device/IsoLoopback/README.md) 两种速率都按 1 ms 收发，高速取 4，全速取 1。

| 控制器 | 端点与寄存器 | 一包完成的判据 |
| --- | --- | --- |
| [H4](https://file.wch.cn/download/file?id=532)、[X305/X315](https://file.wch.cn/download/file?id=566)、[CH585](https://file.wch.cn/download/file?id=494) | EP1～7 按方向设置 `UEP_TX_ISO` 或 `UEP_RX_ISO`，关闭自动翻转和突发模式 | 本方向的 DONE 位置位。等时 IN 与同组的 AF 通知地址互斥 |
| [V205](https://file.wch.cn/download/file?id=537)、[V407/V467](https://file.wch.cn/download/file?id=561)、[CH587](https://file.wch.cn/download/file?id=581)、[CH564](https://file.wch.cn/download/file?id=488) | 同样使用 EP1～7。V407 和 V467 两路 USBHS 各有一套等时寄存器 | 本方向的 DONE 位置位 |
| [V305/V307/V317](https://file.wch.cn/download/file?id=371) | EP1～15 按方向设置 `ENDP_TYPE`，关闭乒乓缓冲和 SOF 重装 | `UIF_TRANSFER` 和令牌方向匹配。单独的 `UIF_ISO_ACT` 不能完成请求 |
| [CH565W、CH569W](https://file.wch.cn/download/file?id=329) | EP1～7 使用单缓冲，IN 设 `RB_UEP_TRES_NO`，OUT 设 `RB_UEP_RRES_NO` | `RB_USB_IF_TRANSFER` 且端点号和方向匹配。`RB_USB_IF_ISOACT` 只表示收到令牌 |

驱动只在接收缓冲就绪时使能 OUT。IN 空闲时返回零长包，应用重新提交前先撤下旧 DMA 地址，处理迟到的完成标志。等时事务不使用 ACK 重试、批量 ZLP 或包间隔计时。包长和取消约定见[等时传输](../README.md#等时传输)。

## CH565W、CH569W 的单缓冲 DMA

[usbhs_ch569.c](usbhs_ch569.c) 使用 `WCH_USBX_CH569`，只开放控制和等时端点。每个非零端点号只能选一个方向。控制器直接忽略等时端点的握手设置，暂停时必须清掉对应方向的使能位。收包时先读共享的 `R16_USB_RX_LEN`，复制有效载荷后才清完成标志。

USBHS 只能访问 [RAMX](../../../boards/single/ch569/README.md#时钟和缓冲区)。驱动按 `UX_MAX_DEVICE_ENDPOINTS` 预留等时中转缓冲，每一块的大小取 `UX_SLAVE_REQUEST_DATA_MAX_LENGTH` 和 1024 B 中较小的值，再向上取整到 16 B。另给 EP0 留出 64 B。应用收发缓冲仍按 4 字节对齐。

## 突发 DMA 寄存器映射

CH564、CH585、CH587 共用[寄存器布局](usbhs_regs_burst.h)。[CH564 映射](usbhs_regs_ch564.h)和 [CH585、CH587 映射](usbhs_regs_ch585.h)分别对照原厂 SDK 校验地址和访问宽度。V205、V407、V467、H4 和 X3x5 直接使用各自 SDK 的寄存器结构。V205、V407、V467、CH564 和 CH587 不开整包空闲计时器，批量 OUT 由收满、短包、取消或超时结束。

## CH585M P4 突发传输

[CH585M 寄存器映射](usbhs_regs_ch585.h)按 CH585EVT-1.9 的 `CH585SFR.h` 检查 USB2 设备寄存器的偏移和宽度。P4 与 X315、H417 共用突发传输逻辑，EP1 OUT 同步切换突发接收和 `UEP_RX_RES_MODE`，EP2 IN 支持突发发送。中断走 ThreadX 统一入口。[TMR2](../../../soc/ch5xx/README.md) 检测整包后的空闲间隔。缓冲大小和连续传输时的 ZLP 处理见 [CDC ACM 回显](../../../examples/USBX/Device/CdcAcmEcho/README.md#ch585m)。

## X315 P1 突发传输

X315 与 H417 共用 EP0、端点 DONE 处理和突发 DMA。[CDC ACM 示例](../../../examples/USBX/Device/CdcAcmEcho/README.md#ch32x315mcu6)在普通 SRAM 中分配两块按 4 字节对齐的缓冲，交替收发。普通回显每块 4 KiB，连续回显每块 10.5 KiB，可装 21 个高速整包。EP1 OUT 先收一包，首包为 512 B 时再用突发 DMA 接收后续数据。EP2 IN 发送超过一包的数据时启用突发，零长度包单独发送。

突发 DMA 驱动切换接收模式时，先让 EP1 返回 NAK，再同步设置 `UEP_RX_BURST` 和 `UEP_RX_RES_MODE` 的 EP1 位。突发接收时两位置 1。回到单包等待、销毁端点或总线复位时，两位都清零。

如果主机和设备已约定每次传输的长度，接收线程可在两次读之间调用 `wch_usbhs_set_rx_gap(0)`。高速端口一次读多个整包时，从首包起就能用突发 DMA。此时空闲不会结束接收，主机少发数据且最后一包为整包时，需补 ZLP，否则设备会继续等待。

短包或满块立即交付。收到整包但缓冲未满时，[TIM2](../../../soc/ch32x315/README.md) 开始单次计时。普通回显等 128 µs，连续回显等 80 µs。到期时若接收长度仍在增加，就重新计时。若没有进展，先暂停 DMA，再交付已确认的字节。这个间隔用于判断空闲，不能用来划分消息或推算往返延迟上限。

## H417 P2 突发传输

参考 CH32H417EVT-1.81 的 `USBHS/DEVICE/SimulateCDC` 和 `UHSIF/UHSIF_SLAVE`。默认每个端点号只用一个方向，最高编号受 `UX_MAX_DEVICE_ENDPOINTS` 限制。EP1 OUT 和 EP2 IN 可使用突发 DMA。其他 OUT 端点逐包接收，按端点独立设置 RX_SIZE、RX_LEN 和 DMA 地址，不改变 EP1 的突发状态。高速批量端点的最大包长为 512 B。中断使用 ThreadX 统一入口。

[七路 CDC ACM](../../../examples/USBX/Composite/MultiCdc/README.md) 和[七路 WinUSB](../../../examples/USBX/Device/WinUsbMultiBulk/README.md) 开启 `UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT` 和 `WCH_USBHS_TX_AF`。EP1～EP7 的 IN、OUT 各有自己的请求、DMA 地址和 DATA 位，同号收发共用 `MAX_LEN`，两边的最大包长须一致。EP0 仍使用一份控制状态。七路 WinUSB 只用 EP1～EP7，下面的通知地址仅用于七路 CDC ACM。

EP9～EP15 的通知 IN 与 EP1～EP7 的批量 IN 成对共用发送寄存器。`UEP_TX_EN` 按逻辑地址使能，`UEP_AF_MODE` 选择当前使用寄存器的地址。中断按物理编号、方向和复用位找到对应请求。若同组另一个地址正在发送或已挂起，驱动拒绝切换。示例不主动上报串口状态，正常回显时发送寄存器留给批量 IN。

- **定长接收**默认按 USBX 请求等到收满、收到短包、被取消或超时。高速 EP1 OUT 和 EP2 IN 每段最多 60 KiB，长度寄存器为 16 位。大请求在完成中断内接续 DMA，保留硬件翻转的 DATA 位。收到短包后不再排下一段。IN 末尾仅按 USBX 请求补零长度包。
- **变长接收**由接收线程在下一次读之前调用 `wch_usbhs_set_rx_gap(40)`，单位为微秒。[TIM6](../../../soc/ch32h4/usbhs_gap.c) 只在收到整包且请求尚未收满时启动。长度仍在增长则重新计时，空闲时先暂停 DMA，再交付已确认的字节。调用 `wch_usbhs_set_rx_gap(0)` 可恢复定长行为，设置不影响在途请求。
- **缓冲区**按 4 字节对齐，OUT 容量是最大包长的正整数倍。一次只向同一端点提交一个请求，返回前不得复用缓冲。V5F 运行时，用 [`WCH_USBHS_DMA`](../../../configs/ux_user.h) 标注静态数据缓冲。该区域位于 V3F 引导核空闲的 SRAM，使用前须由应用或 DMA 写入。
- **停止和恢复**时先禁止新事务，结算已确认的 OUT 长度。若暂停中的 IN 突发无法取得准确进度，则中止该笔传输以免重发。协议引擎持续忙时关闭 DMA 并复位，控制线程重新连接。无法确认 DMA 已停时，驱动以 `WCH_FAULT_USBHS_DMA` 停机。

接线、调试恢复和镜像选择见 [P2 示例](../../../docs/usbx.md#h417-p2-高速设备)，单向传输数据见 [WinUSB 实测](../../../docs/usbx.md#p2-winusb-单向实测)。

## V317 P4 双缓冲传输

以下各节仅适用于 V317。初始化顺序和 DMA 选择参考 [CH32V307EVT-3.22](https://www.wch.cn/downloads/CH32V307EVT_ZIP.html) 的 `USB/USBHS/DEVICE/SimulateCDC`、`CH372Device_Double_Buffering` 以及《CH32FV2x_V3x 参考手册》第 22 章。

### 整包空闲检测

[P4 高速 CDC ACM 回显](../../../examples/USBX/Device/CdcAcmEcho/README.md#ch32v317wcu6-和-ch32h417qeu6)默认调用 `wch_usbhs_set_rx_gap(40)`。EP1 OUT 等待首包时不计时。首个整包到达且缓冲未满时，驱动先回填 DMA 地址，再启动 [TIM2](../../../soc/ch32v317/README.md)。之后每隔 40 µs 检查一次已收字节数。有新数据就重新计时，连续整包无需逐包重装 TIM2。短包、零长度包或满块直接结束接收。

若字节数没有增加，驱动先让端点返回 NAK，等协议引擎空闲，再核对尚未处理的 ACK。若此时刚收到整包且仍有空间，就按新的偏移和 DATA 位重新装入两组 DMA 地址，继续接收。否则按实际长度交付。暂停、取消和复位时均停表。40 µs 是检查间隔，不能据此推算往返延迟上限。

### 整包续传

默认纯整数 M 态下，中断入口先保存调用者寄存器，在关中断状态下调用 `wch_usbhs_try_advance()`。只有非零端点的成功整包、下一整包已预装且未检测到总线复位时，才直接应答、更新空闲 DMA 地址并返回。快速入口禁止调用内核服务、阻塞、开中断或切换线程。

如果主机已确认最后一个 IN 整包且无需补零长度包，快速入口先将该端点设为 NAK，再清除本次传输标志。这样其他端点可以在保存完整现场时继续传输。快速入口返回零时，必须在同一次中断内保持关中断并转到统一入口。`wch_usbhs_isr()` 优先处理总线复位，否则结算暂存的尾包并唤醒线程。下一笔传输的标志留给下一次中断。短包、零长度包、控制请求和错误仍由完整路径处理。

配置时传入 `-DWCH_USBHS_FAST_IRQ=OFF` 可单独关闭此优化。关闭 `WCH_FAST_SWITCH`、启用浮点 ABI 或 TraceX 时也走完整路径。将驱动移到其他同 IP 的板型时，可先只绑定 `wch_usbhs_isr()`。复用快速入口前须核对处理器、ABI、非嵌套中断约定以及线程栈余量。

### 端点和缓冲区

| 地址 | 用途 | 高速 / 全速最大包长 |
| --- | --- | --- |
| EP0 | 控制传输，单次数据阶段上限 256 B | 64 / 64 B |
| 0x01 | 批量 OUT，电脑写入 | 512 / 64 B |
| 0x82 | 批量 IN，电脑读取 | 512 / 64 B |
| 0x83 | CDC ACM 通知端点，示例保留 | 16 / 16 B |

控制器按 DATA0 和 DATA1 在同一端点的两组 DMA 地址寄存器之间切换。驱动为每个非零端点号分配一个方向，预装连续两包，启用硬件自动翻转。每包完成后用端点自身的 DATA 位判断事务是否成功，避免连续整包后紧跟短包时误读共享的 `TOG_OK`。EP0 仍由软件控制 DATA 位。

`INT_BUSY` 在中断标志清除前暂停新事务。两组 DMA 都已预装整包时，`paired` 标记允许驱动在确认本包完整后立即清标志。控制器收发下一包时，驱动更新实际长度并回填空闲寄存器。OUT 短包会提前结束请求，IN 短尾包和零长度包要先改发送长度，这几种情况都不能提前放行。保持 ThreadX 默认的不嵌套中断约定。

- 每个数据端点同时最多有一个在途同步请求。调用者提供 DMA 可访问的 SRAM 地址，按 4 字节对齐。OUT 容量为最大包长的非零整数倍。IN 可以有短尾包。请求完成或取消前不能复用缓冲。
- [CDC ACM](https://github.com/eclipse-threadx/rtos-docs/blob/main/rtos-docs/usbx/usbx-device-stack-5.md) 使用 `UX_DEVICE_ENDPOINT_BUFFER_OWNER=1` 和 `UX_DEVICE_CLASS_CDC_ACM_ZERO_COPY`。WinUSB 配置由自定义类直接提交 USBX 传输请求。两种模式的批量数据直接由 DMA 收发，控制传输仍通过 EP0 暂存。
- 超时、暂停或重置端点时先拒绝新事务，检查 SIE 和尚未处理的完成标志。已获 ACK 的数据计入实际长度。清除 HALT 后从 DATA0 重排两组地址。取消时由 USBX 通知等待线程。
- 如果写入 NAK 前后任一次等待 SIE 空闲超限，驱动会停止整个控制器的 DMA、禁用端点并读回确认，再归还缓冲。控制线程撤销旧连接，等待 600 ms 后重新枚举。应用应按断线处理，主机需重新打开设备。若无法确认 DMA 已停，驱动以 `WCH_FAULT_USBHS_DMA` 停机保护缓冲。
- [串口回显示例](../../../examples/USBX/Device/CdcAcmEcho/example.c)中收发线程的抢占阈值均为 3，防止在查找端点和提交请求之间被控制线程拆除接口。中断保持可用，阻塞时允许控制线程运行。修改线程优先级时需一起核对阈值。

V317 未实现远程唤醒、同号双向数据端点或 USB Host。若更换设备类，请先核对描述符、[USBX 对象上限](../../../configs/ux_user.h)、内存池和端点编号。

### 并行读取

多路独立上行数据可以分别使用批量 IN 端点。主机在每条管道上预先排队读取，一路等待下一次请求时，其他路可以继续发送。各管道只保证自身的传输次序。拆分同一个字节流时，需要由应用标记顺序并在主机重组。

1. 在 [ux_user.h](../../../configs/ux_user.h) 或所有相关目标共用的编译定义中设置 `UX_MAX_DEVICE_ENDPOINTS`。默认值为 3。USBHS 驱动按此值分配 EP1 至 EPn 的状态，EP0 单独保留。硬件端点号上限为 15，编号有空缺时按使用的最大编号预留空间。
2. 例如保留 `0x01` OUT，使用 `0x82`、`0x83`、`0x84` 三个 IN 时，将上限设为 4。同步更新高速和全速框架的配置总长度、接口端点数和端点描述符。确认类驱动能绑定全部端点，重新核算 USBX 内存池、线程栈及 DMA 缓冲。仅修改上限不会新增端点。
3. 每个端点独占自己的传输请求。不同线程可同时提交同步请求，DMA 使用中的缓冲须保持有效且内容不变。撤销配置时逐一终止所有在途请求，再回收缓冲。
4. 给 IN 设置有限超时时，按各管道分到的带宽和每次请求的长度预留调度余量。示例的 `READ_TIMEOUT` 用于 OUT 接收，直接套用到多路 IN 可能使请求在已发送部分数据后超时。重试前检查连接状态和实际完成长度，避免重发已确认的数据。
5. Windows 上可在各批量 IN 管道启用 [WinUSB RAW_IO](https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/winusb-functions-for-pipe-policy-modification)。按实际最大包长的整数倍分配读请求，长度不得超过该管道的 `MAXIMUM_TRANSFER_SIZE`。可从每管排队两个 256 KiB 异步请求开始，完成一笔随即补一笔。启用后由主机应用负责处理传输错误和恢复。
