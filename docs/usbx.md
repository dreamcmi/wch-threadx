<!-- SPDX-License-Identifier: Apache-2.0
     @file usbx.md
     @brief WCH USBX 设备栈的端口选择、等时传输、实板记录与移植方法。 -->

# USBX 设备协议栈

## 适配情况

当前适配 Eclipse ThreadX USBX `v6.5.2.202603_rel` 设备栈，复用官方 `ports/generic/inc` 通用端口，底层临界区和同步对象走 ThreadX。[USBX 示例](../examples/USBX/README.md)按板型选择。普通数据收发见 [CDC ACM 回显](../examples/USBX/Device/CdcAcmEcho/example.c) 与 [WinUSB 批量回显](../examples/USBX/Device/WinUsbBulk/example.c)，单向带宽见 [CDC ACM 和 WinUSB 吞吐测试](../examples/USBX/Performance/ThroughputBench/README.md)。

## 等时传输

从源码构建上位机并检查全速、高速收发，见 [USBX 等时测试工程](../tests/usbx/README.md)。三个示例共用同一套设备预检、分轮测试和报告命令。

先在[能力清单](../manifests/targets.json)的 `usbx_iso` 中查完整料号，再按[端口与接线表](../ports/usbx/README.md#等时传输)选择 `-DWCH_USBX_PORT=FS` 或 `-DWCH_USBX_PORT=HS`。每份镜像只启用一个控制器。清单列出可构建的组合，已有的实板验证见[下表](#实板记录)。

| 目标 | 默认 D− / D+ | 选择第二路 |
| --- | --- | --- |
| [CH582F、CH582M、CH583M](../boards/single/ch5xx/README.md#ch582-和-ch583-的第二路全速口) | FS，PB10 / PB11 | 保持 `FS`，加 `-DWCH_USBX_FS2=ON`，接 PB12 / PB13 |
| [CH32V407、CH32V467](../boards/single/ch32v407/README.md) | HS，PA11 / PA12 | 保持 `HS`，加 `-DWCH_USBX_HS2=ON`，接 PB6 / PB7。两款 RET6 封装均只支持第一路 |
| [V203、V208 的双全速口型号](../boards/single/usbd/README.md) | FS，PB6 / PB7 的 USBHD | 保持 `FS`，加 `-DWCH_USBX_USBD=ON`，接 PA11 / PA12 的独立 USBD |

可选料号分别列在 `usbx_fs2`、`usbx_hs2` 和 `usbx_usbd.optional`。换回第一路时把对应选项改为 `OFF` 并重新构建。只有独立 USBD 的封装见 `usbx_usbd.only`，默认启用 USBD。

[等时回显 IsoLoopback](../examples/USBX/Device/IsoLoopback/README.md) 用于检查双向收发。Windows 上运行示例中的 `echo.py`，脚本切到接口 0 的 Alt 1，每毫秒向 `0x02` 写一包，从 `0x81` 读回并检查序号、内容和丢包。两个方向的最大包长都是 64 B。[Audio](../examples/USBX/Device/Audio/README.md) 和 [Video](../examples/USBX/Device/Video/README.md) 分别演示麦克风和摄像头等时 IN。

每次请求传一个包。IN 可发零长包或短包，OUT 按描述符最大包长提交，完成后读 `ux_slave_transfer_request_actual_length`。错过的服务间隔不会重传。驱动不支持高速每微帧两次或三次事务。

| 控制器 | 等时包上限 | 1 ms 服务间隔的 `bInterval` |
| --- | --- | --- |
| [USBFS](../ports/usbx/usbfs/README.md#等时端点) | EP1、EP2 为 64 B，EP3 按控制器为 64 或 1023 B | 1 |
| [独立 USBD](../ports/usbx/usbd/README.md) | EP1～EP3 选一个 IN 和一个 OUT，每包最多 64 B | 1 |
| [USBHS](../ports/usbx/usbhs/README.md#等时端点) | 高速 1024 B，回落全速后 1023 B | 高速 4，全速 1 |

实际包长还受 `UX_SLAVE_REQUEST_DATA_MAX_LENGTH` 限制。CH565W 和 CH569W 的 [USBHS 驱动](../ports/usbx/usbhs/usbhs_ch569.c)只用 RAMX 做 DMA。移植时须把 [`.usb_dma`](../configs/ux_user.h) 放在 RAMX 的前 32 KiB 内，EP0 和各端点的暂存区按 16 字节对齐。应用缓冲区可留在普通 RAM，由驱动逐包复制。

H417 用 V5F 跑 USBHS Audio 或 Video 时，[示例公共层](../examples/USBX/common/ux_example_common.c)给 `ux_system_initialize()` 传入两块内存。普通池放在 V5F 的 DTCM，供类对象、写线程栈和帧队列使用。端点池放在 USBHS 能访问的共享 SRAM（`.usb_dma`），供控制端点和一个等时 IN 端点使用。池大小为两个请求缓冲的长度之和再加 512 字节，包含分配器开销和对齐余量。增加数据端点时要为每个新增请求缓冲留出空间。IsoLoopback 自行提供 DMA 缓冲，不走这条分配路径。

## 实板记录

| 实板 | 设备口与运行核 | 构建预设与说明 |
| --- | --- | --- |
| CH32H417QEU6-R0-1V1 | P1 USBFS，V3F 单核纯 M 态 | `dual-usbx-fs` / `dual-usbx-fs-winusb`，见 [USBX 示例总表](../examples/USBX/README.md) |
| CH32H417QEU6-R0-1V1 | P2 USBHS，V3F 或 V5F 单核纯 M 态 | `dual-usbx-hs` / `dual-usbx-hs-stream` / `dual-usbx-hs-winusb` / [`dual-usbx-multi-winusb`](../examples/USBX/Device/WinUsbMultiBulk/README.md) / [`dual-usbx-winusb-serial`](../examples/USBX/Device/WinUsbSerial/README.md) / `dual-usbx-composite` / [`dual-usbx-multi-cdc`](../examples/USBX/Composite/MultiCdc/README.md) / `dual-usbx-speed-cdc` / `dual-usbx-speed-winusb`，见 [USBX 示例总表](../examples/USBX/README.md) |
| CH32V317WCU6 | P4 USBHS 或 P6 USBFS，纯 M 态 | [V317 单口预设](../cmake/single/README.md#usbx-设备) |
| CH32X315MCU6 | P1 USBHS，V3F 纯 M 态 | `single-usbx-x315` / `single-usbx-x315-stream`，实测 [CDC ACM 回显](#x315-p1-高速-cdc-acm) |
| CH585M | P1 USBFS 或 P4 USBHS，V3C 纯 M 态 | [单口预设](../cmake/single/README.md#usbx-设备)，实测 [CDC ACM 回显](#ch585m-全速和高速-cdc-acm) |
| CH592F | USBFS，V4C 纯 M 态 | `single-usbx-ch592f-fs`，实测 [CDC ACM 回显](#ch592f-全速-cdc-acm) |

2026-12-29，H417 上 13 个示例通过主机短测，复合设备使用 P2 高速口。

2026-12-30，在 H417 上分别核对了 P1 全速和 P2 高速的协商速率及等时端点。两个口的 [IsoLoopback](../examples/USBX/Device/IsoLoopback/README.md) 都通过了双向逐包比对。P1 的 [Audio](../examples/USBX/Device/Audio/README.md) 和 [Video](../examples/USBX/Device/Video/README.md) 通过了多次开流及内容校验。P2 的音频和视频都出现过停流。

2026-12-31，分开普通池和端点池后，P2 高速 Video 通过反复开流和 5 分钟连续取流，4,500 帧灰度条逐字节一致。P2 高速 Audio 在机身直连口和原集线器上各通过 10 轮 [WASAPI 独占事件采集](../examples/USBX/Device/Audio/README.md#注意事项)，其中各有一轮 5 分钟连续取流，波形和采样位置均通过检查。用原程序独占轮询时，集线器接法通过了 7 轮，直连口开头仍有连续零值。其他型号和 P2 回落全速须另测。

[PowerAndDescriptors](../examples/USBX/Device/PowerAndDescriptors/README.md) 仅部分验证。P1 的描述符、CDC 状态查询和拔插事件符合预期。关闭串口等待 55 秒，未观察到主机授权远程唤醒或空闲挂起。拔插触发的挂起与恢复事件不能证明主动唤醒，当前 DCD 尚未实现设备主动远程唤醒。

## CH592F 全速 CDC ACM

CH592F 从应用 Flash 启动，系统时钟为 60 MHz。全速批量端点每包最多 64 B。[USBFS 单缓冲驱动](../ports/usbx/usbfs/README.md)用 16 位寄存器指定 DMA 地址，提交前先检查缓冲区是否完整落在 26 KiB SRAM 内。[构建脚本](../tools/single/prepare.py)把中断入口、USBFS 处理函数和收发线程切换时常用的代码放在 `.highcode` 段，启动时复制到 SRAM 执行。

CH592F 和 CH585M 共用 [TMR2 空闲检测](../soc/ch5xx/usb_gap_tmr2.c)。CH592F 在首个整包后等待 120 µs，后续整包将计时器重装为 200 µs。收到短包或填满缓冲区就立即交付数据。

Windows 主机已验证全速枚举、单向收发、整包往返和连续回显。接线、构建和串口识别见 [CDC ACM 回显](../examples/USBX/Device/CdcAcmEcho/README.md#ch592f)。

## CH585M 全速和高速 CDC ACM

CH585M 实板分别从 SRAM 运行全速和高速镜像。Windows 主机已验证 P1 和 P4 的枚举、整包往返和大块数据回显。P1 用 [USBFS 单缓冲 DMA](../ports/usbx/usbfs/README.md)，批量端点最大包长为 64 B。P4 用 [USBHS 突发 DMA](../ports/usbx/usbhs/README.md#ch585m-p4-突发传输)，高速枚举时为 512 B。两个端口分别构建，都用 [TMR2](../soc/ch5xx/README.md) 检测整包后的空闲间隔。接线、供电、构建及串口识别见 [CDC ACM 回显](../examples/USBX/Device/CdcAcmEcho/README.md#ch585m)。

## X315 P1 高速 CDC ACM

CH32X315MCU6 从 SRAM 运行时，Windows 确认 P1 以 USB 2.0 High-Speed 枚举，EP1 OUT 和 EP2 IN 的最大包长均为 512 B。[突发 DMA 与 TIM2 空闲计时](../ports/usbx/usbhs/README.md#x315-p1-突发传输)已上板验证。普通回显已验证短包、整包、跨包和重开串口。`single-usbx-x315-stream` 用于主机持续读写的场景，已通过多轮 64 MiB 随机数据回显的逐字节比对。Flash 冷启动尚未验证。接线、构建和主机操作见 [CDC ACM 回显](../examples/USBX/Device/CdcAcmEcho/README.md#ch32x315mcu6)。

在这块板上，内核空闲时执行 `WFI` 后仍能收到 SETUP 中断，但 EP0 缓冲区里没有有效请求，Windows 枚举失败。[X315 USBX 配置](../cmake/single/usbx.cmake)因此定义了 `TX_NO_WFI`，空闲功耗可能增加。其他 X315 示例的空闲策略不变。

## H417 P1 全速设备

`dual-usbx-fs` 和 `dual-usbx-fs-winusb` 分别构建 CDC ACM 和 WinUSB。P1 以 USB 全速 12 Mbps 工作，批量端点最大包长 64 B。板端从 25 MHz 参考时钟经 USBHS PLL 取 480 MHz，再十分频给 USBFS。P1 预设只启动 USBFS 设备控制器。

### 接入与收发

1. 按 [USBX 示例总表](../examples/USBX/README.md)构建。移植到自己的 V3F 工程时，沿用[设备栈源文件清单](../cmake/usbx.cmake)、[H417 构建选项](../cmake/dual/usbx.cmake)和 [ux_user.h](../configs/ux_user.h)。保留 ThreadX 工程的 `WCH_SOC_CH32H4`，设备栈、驱动与应用统一定义 `UX_INCLUDE_USER_DEFINE_FILE`、`WCH_USBX`、`WCH_USBX_FS`、`WCH_USBX_H417` 和 `WCH_USBFS_RX_GAP`。WinUSB 另加 `WCH_USBX_WINUSB`。
2. 加入[板级下拉与时钟](../boards/dual/usbfs.c)、[全速驱动](../ports/usbx/usbfs/README.md)、[TIM6 计时](../soc/ch32h4/usbfs_gap.c)和[中断向量](../soc/ch32h4/usbfs_irq.S)。[usb_gap_tim6.h](../soc/ch32h4/usb_gap_tim6.h) 和计时驱动放在同一目录。保留 SysTick0 作为 ThreadX 时基，独占 TIM6。在线程里完成 USBX 和类初始化，再调用 `wch_usbfs_start()`。启动后禁止用 EVT 的 SysTick 延时函数。
3. 收发线程共用四块字对齐的 1 KiB 缓冲。设备未配置时接收线程等待信号量，配置后读请求等待首包，空闲时不再每 2 ms 超时返回。短包或满块立即交付。收到 64 B 整包且仍有空间时，重启 TIM6 单次计时，包间空闲达到 155 µs 后交付已收字节。这个间隔不能用作业务消息边界。
4. Release 默认开启 `WCH_USBFS_FAST_IRQ`。仅连续整包续传可在关中断期间更新 DMA 和 DATA 位并直接返回。硬浮点构建保护调用者的浮点寄存器和 FCSR。末包、控制请求、复位及 TIM6 到期都经过 ThreadX 统一入口。调试、无优化、TraceX 或显式关闭快入口时，全部走常规路径。

### H417 实测

2026-12-28 在 CH32H417QEU6-R0-1V1 上使用 CH32H417EVT-1.81、ThreadX `v6.5.2.202603b_rel`、WCH GCC 12.2.0、Release `-O3`、`rv32imafc/ilp32f`，V3F 100 MHz，SysTick0 1 kHz。Windows 主机通过 USB-A 转 Type-C 数据线接 P1，P1 与 LinkE 共用集线器。测试镜像从 SRAM 运行，未写入 Flash。

**主工程回显**使用两个预设各自的目标文件重链接到 SRAM。除复位向量首项外，`.highcode` 和 `.data` 与对应的正式镜像逐字节一致。主机预挂读请求，从提交写入到收齐数据计时。7 种长度各预热 8 次、正式测 200 次，另测 84 项变长数据和 3 轮 2 MiB 长流。每种接口各方向校验 7,891,811 B，板端计数吻合，故障码均为零。

| 模式 | 64 B 往返 P50 | P99 | 最大值 | 长流回显中位数 |
| --- | ---: | ---: | ---: | ---: |
| CDC ACM | 0.495 ms | 1.158 ms | 2.201 ms | 0.5464 MB/s |
| WinUSB | 0.450 ms | 0.640 ms | 0.892 ms | 0.5693 MB/s |

回显吞吐只按一份有效载荷计算，1 MB = 10⁶ B。延迟包含 Windows 调度，长尾会随主机负载变化。155 µs 是设备等待下一包的时间，不能用作往返延迟上限。

此次复测使用当时拆分后的 USBX 回显示例。CDC ACM 和 WinUSB 的正式 BIN 分别为 37,048 B 和 35,748 B。两种配置的设备描述符和字符串均与重写前一致，WinUSB 的兼容 ID 和接口 GUID 也未改变。

**优化对照**使用同一块板和相同回显负载，另加测量探针。CPU 占用按 500 ms 窗口内的非空闲时间估算，取中位数，包含中断、调度及探针开销。主工程计时版 CDC ACM 和 WinUSB 分别取 5 和 4 个空闲窗口，长流分别取 23 和 22 个窗口。空闲读超时从每秒约 500 次降至 0。

| 接口与版本 | 64 B 往返 P50 / P99（ms） | 空闲 CPU | 长流回显 CPU |
| --- | ---: | ---: | ---: |
| CDC ACM，原 2 ms 超时 | 1.641 / 2.345 | 1.54% | 11.21% |
| CDC ACM，早期优化实验 | 0.451 / 0.924 | 0.44% | 7.15% |
| CDC ACM，主工程计时版 | 0.471 / 0.810 | 0.43% | 8.81% |
| WinUSB，原 2 ms 超时 | 1.642 / 3.845 | 1.42% | 11.27% |
| WinUSB，早期优化实验 | 0.407 / 1.842 | 0.44% | 6.30% |
| WinUSB，主工程计时版 | 0.450 / 2.025 | 0.43% | 9.89% |

早期实验依赖已检查过的纯整数叶函数。主工程把 TIM6 操作独立到芯片层，并按硬浮点 ABI 保护现场。主工程计时版长流 CPU 高于早期实验。WinUSB 计时版的 128 B 往返中出现一次 20.950 ms 长尾，数据校验通过，原因未定位。正式预设不含计时探针。

**单向吞吐**来自独立压测固件。该固件用 16 KiB DMA 块和单向预装，每个方向各测 3 轮 4 MiB 并校验数据。表中为各方向中位数。CDC 测试期间集线器曾重新枚举，重连后完整复测通过。主工程保留支持双向并行的回显实现。

| 模式 | 电脑写入板端（OUT） | 电脑读取板端（IN） |
| --- | ---: | ---: |
| CDC ACM | 0.87273 MB/s | 0.85686 MB/s |
| WinUSB | 0.87884 MB/s | 0.88341 MB/s |

## H417 P2 高速设备

[USBX 示例总表](../examples/USBX/README.md)列出了 P2 CDC ACM、WinUSB 与复合设备预设。以下预设均为 USB 2.0 设备模式。选 V3F 时由它直接运行应用，选 V5F 时 V3F 只负责引导。P1、USBSS 和 Host 不参与 P2 回显。

主工程的 [CDC ACM](../examples/USBX/Device/CdcAcmEcho/example.c) 与 [WinUSB](../examples/USBX/Device/WinUsbBulk/example.c) 回显示例交替使用双缓冲块。高速协商成功后，批量 OUT 和 IN 最大包长均为 512 B。OUT 等待首包时不轮询，收到短包就交付。若首包是整包且仍有空间，驱动继续用突发 DMA 接收。收满、收到短包或检测到空闲时，线程按实际长度回送。

[H417 构建配置](../cmake/dual/usbx.cmake)选择 `WCH_USBX_PORT=HS` 并定义 `WCH_USBX_H417`。[公共构建脚本](../cmake/usbx.cmake)为突发 DMA 定义 `WCH_USBX_HS`、`WCH_USBHS_BURST` 和 `WCH_USBHS_RX_GAP`。移植时保留 `WCH_SOC_CH32H4`，编入[板级 usbhs.c](../boards/dual/usbhs.c)、[TIM6 驱动](../soc/ch32h4/usbhs_gap.c)和[中断向量](../soc/ch32h4/usbhs_irq.S)。[usb_gap_tim6.h](../soc/ch32h4/usb_gap_tim6.h) 和计时驱动放在同一目录。

USBHS 独占 TIM6，ThreadX 节拍可用 V3F 的 SysTick0 或 V5F 的 SysTick1。[USBX 公共初始化](../examples/USBX/common/ux_example_common.c)用 `wch_usbhs_set_rx_gap(40)` 设置收包间隔。首个整包到达且缓冲区仍有空间时，[驱动](../ports/usbx/usbhs/usbhs_burst_dma.c)启动 TIM6 单次计时。40 µs 后若接收长度有增长就重新计时。这个间隔只用于交付未满的缓冲区，应用协议需要自行约定消息长度或分隔符。

P2 与 X315 共用突发接收逻辑。切换 EP1 OUT 时，驱动在 NAK 期间同步设置 `UEP_RX_BURST` 和 `UEP_RX_RES_MODE`。普通回显沿用 USBX 自动补 ZLP 的方式。主机能持续提交读请求时，可选 [`dual-usbx-hs-stream`](../examples/USBX/Device/CdcAcmEcho/README.md#连续回显) 让满块之间直接续发。下文的历史实测未覆盖这两项改动。

### P2 排错

| 现象 | 建议先检查 |
| --- | --- |
| 上电后没有设备，或 Windows 报端口重置失败 | 等待约 5 秒的调试窗口结束。确认板端 LinkE 线已全部拔下，仅接 P2，再用配套数据线直连电脑重新枚举 |
| 只能看到全速设备 | 回显示例的序列号为 `WCHCDC0100`（CDC ACM）或 `WCHWIN0201`（WinUSB），全速和高速共用。检查主机报告的协商速度，高速批量端点的最大包长为 512 B，全速为 64 B |
| WinUSB 写入整包后读取一直等待 | 按已知回显长度提交读取，特别是 512 B 的整数倍。WinUSB 回显不会为每次整包写入额外补发零长度包 |
| 切换到 V5F 后没有启动 | 确认从偏移 `0` 烧录了带 V3F 引导的 `v5f_pair.bin`。单独的 `v5f.bin` 缺少引导 |

### P2 统一测速

[ThroughputBench](../examples/USBX/Performance/ThroughputBench/README.md) 将普通回显与定长测速分开。用 `dual-usbx-speed-cdc` 和 `dual-usbx-speed-winusb` 分别构建，切换时保持同一运行核。上位机独立测量 OUT、IN、回显。只有前两项与单向带宽目标比较。定长请求从首包起使用突发 DMA，按剩余长度收尾，无须等待空闲间隔。

### P2 WinUSB 单向实测

下表和[两核测速图（PNG）](images/ch32h417-usbhs.png)记录历史 WinUSB 专项固件的单向吞吐。该次测试的主机请求大小和计时终点与上述统一测速有差异。

2026-12-28 在 CH32H417QEU6-R0-1V1 上用 Windows WinUSB 直连 P2。两核分别运行，先测电脑写入，再测电脑读取。每个核的每个方向各测 32 轮，每轮 16 MiB，合计 512 MiB。每轮均校验数据，无短读或数据错误。

| 运行核 | 电脑写入板端 OUT 中位数（范围），Mbps | 电脑读取板端 IN 中位数（范围），Mbps |
| --- | ---: | ---: |
| V3F 100 MHz | **375.24**（371.15～376.03） | **383.48**（381.66～383.89） |
| V5F 400 MHz | **377.41**（375.92～378.63） | **387.47**（386.28～387.66） |

单向固件把一个 USBX 请求分成多段 60 KiB DMA，在完成中断里接续。V3F 的 OUT 用两段、IN 用三段，V5F 两个方向均用三段。主机普通写请求为 4 MiB，`RAW_IO` 读请求为 1 MiB，最多同时排队 8 个请求。OUT 计时包含板端校验和完成应答，IN 收齐有效数据即停表，随后由电脑校验。两组均未达到 420 Mbps，未测同时双向满载。CDC ACM 也支持回显，表中数据仅适用于 WinUSB。

## V317 高速与全速设备

CH32V317WCU6 使用外部 8 MHz 晶振倍频到 144 MHz，高速 PHY PLL 从 HSE 二分频拿 4 MHz 参考时钟，全速口也从这个 PLL 取 48 MHz。

板子上两个 USB 口各有一套独立的设备控制器驱动（DCD）。批量和中断端点的配置如下。

- P4 高速口（USBHS，PB6 / PB7）对应 [双缓冲驱动](../ports/usbx/usbhs/usbhs_pingpong_dma.c)。非零数据端点使用硬件双缓冲 DMA 预装和自动翻转 DATA0/1，一个端点号只配一个方向。纯整数 M 态且关闭 TraceX 时，默认开启快速整包续传入口（`WCH_USBHS_FAST_IRQ`），连续整包直接在关中断里换 DMA 地址续传，不走完整的 ThreadX 现场保存和调度，碰到尾包、短包、控制请求或复位再转回完整入口唤醒线程。数据端点上限可通过 `UX_MAX_DEVICE_ENDPOINTS` 调整（默认 3，硬件上限 15），可扩成多条批量 IN 管道并行上行。
- P6 全速口（USBFS，PA11 / PA12）对应 [单缓冲驱动](../ports/usbx/usbfs/usbfs_packet_dma.c)。驱动走单缓冲模式，逐包把应用缓冲区设成 DMA 基址并由软件翻转 DATA 位，目前支持 EP1～EP3。

两套驱动都在优先级 3 的内部控制线程里处理 EP0，补齐了 USBX v6.5.2 的重复 `SetConfiguration`、`SetInterface` 和端点状态校验等标准请求。遇到协议引擎（SIE）异常持续忙时，驱动会强停 DMA、等 600 ms 后复位重枚举；如果连 DMA 都确认停不下来，会直接调用 `wch_panic` 停机保护内存。

CDC ACM 开启 `UX_DEVICE_ENDPOINT_BUFFER_OWNER=1` 和 `UX_DEVICE_CLASS_CDC_ACM_ZERO_COPY`，批量数据直接 DMA 进出应用缓冲。WinUSB 带 Microsoft OS 1.0 描述符，Windows 自动绑定系统 WinUSB 驱动，不分配 COM 口。两个示例均可选择 P4 或 P6。[当前构建](../cmake/single/README.md#usbx-设备)每个镜像只启用一个控制器，`WCH_USBX_PORT` 仅接受 `HS` 或 `FS`。

P4 高速 CDC ACM 回显默认用 [TIM2 检查整包后的空闲间隔](../ports/usbx/usbhs/README.md#整包空闲检测)。检查间隔为 40 µs。需要把 TIM2 留给 ThreadX 时，配置时加 `-DWCH_USBX_V317_GAP=OFF`。下表的历史数据未覆盖这项改动。

V317 的 P4 和 P6 都支持[等时 IN 和 OUT](#等时传输)。P4 的等时端点关闭双缓冲，P6 的等时 OUT 先收进端点暂存区。两个口都未实现主动远程唤醒、同端点号双向复用以及 USB Host。

### V317 实测

以下是 CH32V317WCU6（144 MHz、32 KiB RAM、WCH GCC 12.2.0、Release `-O3`、`rv32imac/ilp32`、纯 M 态）直连 Windows x64 主机的历史实测。双口并发和端口间故障隔离使用旧版双栈固件，当前预设已移除该模式。方向以电脑为准，速率取十进制 MB/s（乘 8 为 Mbps）中位数，回显按完成往返的一份有效载荷计，全程逐字节核对。

| 模式 | 电脑写（OUT） | 电脑读（IN） | 双向回显 | 条件与备注 |
| --- | ---: | ---: | ---: | --- |
| P4 USBHS 单口 WinUSB | 35.1～**39.1 MB/s** | **30.9 MB/s**（单管） | 14.9～**15.6 MB/s** | 64 KiB×8 写 35.1 MB/s；主机匹配 10 KiB×16 轮询写 39.1 MB/s |
| P4 USBHS 三管 IN 并行（WinUSB + `RAW_IO`） | — | **40.6 MB/s（325.0～325.7 Mbps）** | — | 4 KiB 块连续 64 轮（3 GiB）零错零超时，中位数 325.02 Mbps；1 KiB 块 12 轮中位数 325.45 Mbps |
| P4 USBHS 单口 CDC ACM | **33.9 MB/s** | **25.4～25.6 MB/s** | 14.3～**14.9 MB/s** | Windows 自带 `usbser` |
| P6 USBFS 单口（CDC / WinUSB） | **1.11～1.14 MB/s** | **1.14～1.15 MB/s** | **0.55 MB/s** | 接近全速批量带宽上限 |
| 双口并发（P4 WinUSB + P6 CDC ACM） | P4 35.1 / P6 0.99 MB/s | P4 28.9 / P6 1.14 MB/s | **P4 14.44 / P6 0.556 MB/s** | 三组共 192 轮（4.62 GB 随机数）零错零掉线；回显中位数取自其中 128 轮大块长测 |

Windows Hub 描述符核验、WinUSB 74 项 EP0 控制请求、短包/整包/ZLP、P4 强制全速模式（64 B 端点）以及 5 次软件复位重连均已通过。故障隔离方面，诊断固件分别对 P4 和 P6 各模拟 3 次 SIE 持续忙，出事端口都会停 DMA、等 600 ms 后重新枚举，另一口始终保持原句柄并继续正常回显（6 次测试期间对端累计验证约 60.4 MB 零出错）。

旧版回显示例重写时，当时的五种 Release 预设均完成离线构建，设备、字符串和微软扩展描述符与原版逐字节一致。2026-12-29 的主机短测使用 H417，未重测 V317 硬件。

32 KiB SRAM 下，增加业务线程或对象前应先调整 [USBX 公共缓冲与栈配置](../examples/USBX/common/ux_example_common.h)并重新核算。

物理手动拔插 USB 线、USB 挂起与唤醒、P4 经过外部全速集线器自动降速，以及在 MRS3 IDE 中编译调试尚未实测。

## V317 移植步骤

### 1. 先在本仓库跑通预设

```powershell
python tools/fetch.py --target ch32v317wcu6 --usbx
$preset = 'single-usbx-v317'   # P4 高速 CDC ACM
cmake --preset $preset
cmake --build --preset $preset
```

四个回显预设对应的设备口和示例见 [V317 USBX 预设表](../cmake/single/README.md#usbx-设备)。MRS3 导出范围见[工具说明](../tools/README.md)。

> **双口供电注意**：CH32V317 官方评估板原理图上 P4 和 P6 的 VBUS 直接连在同一条 5 V 电源网上，开关 S3 隔不开两口。同时插两根 USB 线前先确认两路上游电源有隔离，避免反向供电。

烧录 `single.bin` 后，CDC ACM 可在电脑串口工具里发数据看回显。WinUSB 会自动绑定驱动并暴露接口 GUID `{F7ADB823-FFAC-4625-A5EA-28D0368F363A}`，主机在接口 0 用 `WinUsb_WritePipe`（`0x01`）写入、`WinUsb_ReadPipe`（`0x82`）读回。

### 2. 手动移植单口到你自己的工程

前提是工程里已经跑通 [ThreadX](threadx.md)，外部 8 MHz 晶振，系统时钟配到 144 MHz，且工程包含原厂 `ch32v30x_rcc.c`。

#### 第一步：准备文件

- USBX 官方源码（`v6.5.2.202603_rel`）：头文件加 `common/core/inc` 和 `ports/generic/inc`（用 CDC ACM 再加 `common/usbx_device_classes/inc`）；源文件只编设备栈需要的 `common/core/src/` 下 `ux_system_*.c`、`ux_utility_*.c`、`ux_trace_*.c`、`ux_device_stack_*.c`（用 CDC ACM 再加 `common/usbx_device_classes/src/ux_device_class_cdc_acm_*.c`）。
- 把 `configs/` 加入头文件搜索路径。P4 和 P6 共用 [ux_user.h](../configs/ux_user.h)、[usb_phy.h](../boards/single/ch32v317/usb_phy.h) 和 ThreadX 的 `wch_fault.h`。
- P4 和 P6 共用 [ports/usbx/](../ports/usbx/README.md) 下的四个头文件 [dcd_state.h](../ports/usbx/dcd_state.h)、[dcd_requests.h](../ports/usbx/dcd_requests.h)、[dcd_transfer.h](../ports/usbx/dcd_transfer.h)、[dcd_control.h](../ports/usbx/dcd_control.h)。保留这四个文件与端口子目录的相对位置。
- P4 高速口编译 [板级 usbhs.c](../boards/single/ch32v317/usbhs.c) 和 [USBHS 双缓冲驱动](../ports/usbx/usbhs/usbhs_pingpong_dma.c)。保留驱动同目录下的 [wch_usbhs.h](../ports/usbx/usbhs/wch_usbhs.h) 和 [usbhs_common.h](../ports/usbx/usbhs/usbhs_common.h)。启用整包空闲检测时，再编入 [TIM2 驱动](../soc/ch32v317/usbhs_gap.c)，保留它引用的 [../common/usb_gap_tim2.h](../soc/common/usb_gap_tim2.h) 的相对路径。
- P6 全速口编译 [板级 usbfs.c](../boards/single/ch32v317/usbfs.c) 和 [USBFS 单缓冲驱动](../ports/usbx/usbfs/usbfs_packet_dma.c)。保留驱动同目录下的 [wch_usbfs.h](../ports/usbx/usbfs/wch_usbfs.h) 和 [usbfs_regs_ch32.h](../ports/usbx/usbfs/usbfs_regs_ch32.h)。

#### 第二步：加编译宏与绑定中断

全局保留 V317 的 `CH32V30x_D8C`，定义 `UX_INCLUDE_USER_DEFINE_FILE` 和 `WCH_USBX`。P4 加 `WCH_USBX_HS` 与 `WCH_USBHS_PINGPONG`，启用 TIM2 时再加 `WCH_USBHS_RX_GAP`。P6 加 `WCH_USBX_FS`。复用示例 WinUSB 类时加 `WCH_USBX_WINUSB`。使用等时端点时为驱动和应用加 `WCH_USBX_ISO`。

编译 [vectors.S](../soc/common/vectors.S) 时，传入与 C 代码相同的端口宏。这个文件已绑定所选 USB 口和可选的 TIM2 中断，不要重复定义这些向量。旧版 V317 单口工程仍可使用 `WCH_USBHS_DOUBLE_BUFFER`，[USBHS 头文件](../ports/usbx/usbhs/wch_usbhs.h)会将它映射到 `WCH_USBHS_PINGPONG`。重新导出 MRS3 工程前，先用当前 CMake 配置更新编译清单。旧双口宏 `WCH_USBX_DUAL` 已停用，P4 和 P6 需分别构建。

如果工程自行维护向量表，没有编入上述 `vectors.S`，可在扩展名为 `.S` 的汇编文件中按端口绑定中断。初次移植先用统一入口。

```asm
#include "wch_irq.h"
#ifdef WCH_USBX_FS
    WCH_THREADX_IRQ USBFS_IRQHandler, wch_usbfs_isr
#elif defined(WCH_USBX_HS)
    WCH_THREADX_IRQ USBHS_IRQHandler, wch_usbhs_isr
#ifdef WCH_USBHS_RX_GAP
    WCH_THREADX_IRQ TIM2_IRQHandler, wch_hs_gap_isr
#endif
#endif
```

P4 枚举和收发稳定后，纯整数 M 态下的批量回显示例可以启用快速续传。复合设备和等时示例使用常规入口。[单核构建脚本](../cmake/single/usbx.cmake)还要求开启 `WCH_FAST_SWITCH` 并关闭 TraceX。自行维护向量表时，按 [soc/common/vectors.S](../soc/common/vectors.S) 中的 `WCH_USBHS_FAST_IRQ` 分支替换上面的 USBHS 入口，再定义该宏。

#### 第三步：在线程里按顺序启动

控制器复位时会调用 `tx_thread_sleep()`。在 `example_init()`（由 `tx_application_define()` 调用）里创建线程，等调度器启动后再由工作线程调用 [ux_example_common.c](../examples/USBX/common/ux_example_common.c) 的 `ux_example_stack_start()` 与 `ux_example_dcd_start()`。初始化顺序如下。

```c
ux_system_initialize(ux_memory_pool, sizeof(ux_memory_pool), UX_NULL, 0);
ux_device_stack_initialize(high_speed_desc, sizeof(high_speed_desc),
                           full_speed_desc, sizeof(full_speed_desc),
                           strings, sizeof(strings) - 1,
                           languages, sizeof(languages), UX_NULL);
/* 注册 CDC ACM 类，或注册自定义 WinUSB 类 + Microsoft 扩展 */
ux_device_stack_class_register(...);
#ifdef WCH_USBHS_RX_GAP
wch_usbhs_set_rx_gap(40u);  /* P4 高速 CDC ACM，单位 µs */
#endif
wch_usbhs_start();   /* 全速口调 wch_usbfs_start() */
```

#### 第四步：移植注意事项

V317 的 USBHS 和 USBFS 批量回显直接用应用提供的缓冲区做 DMA。缓冲区必须位于 DMA 可访问的 SRAM 且 4 字节对齐，在请求完成或取消前不能改内容或复用。批量 OUT 接收长度必须是最大包长（高速 512 B、全速 64 B）的非零整数倍。批量 IN 允许发短尾包。

DCD 内部控制线程优先级是 3。收发业务线程（如优先级 5）在 `tx_thread_create()` 时建议把抢占阈值设为 3，防止线程刚拿到端点句柄还没提交请求，控制线程突然抢占并拆除接口。线程进入阻塞等待后控制线程仍可正常运行。

需要开多条高速 IN 管道时，在全局宏或 `ux_user.h` 把 `UX_MAX_DEVICE_ENDPOINTS` 调大（例如 1 条 OUT `0x01` 加 3 条 IN `0x82`/`0x83`/`0x84` 设为 4，上限 15），同步更新高/全速描述符，并重算内存池和 DMA 缓冲。主机端可在各 IN 管道开启 WinUSB `RAW_IO`，每管预排两个 256 KiB 异步读。多路 IN 设置超时要留足调度余量（例如 8 tick），不要直接照搬 OUT 的 2 tick。

只初始化所选端口。P4 和 P6 若直接调用两次设备栈初始化，会覆盖 USBX 的全局指针 `_ux_system_slave`。旧版双口固件曾用符号重命名隔离两套栈，当前[单核构建](../cmake/single/usbx.cmake)不再执行该步骤。

示例沿用了 EVT 的演示 VID/PID（`1A86:FE0C`），产品固件必须换成合法授权的 VID/PID 和唯一序列号。另外，程序运行中重新连接 WCH-LinkE 的 OpenOCD 会话后，HSE 和 USBHS PHY PLL 的使能位可能已被清零，此时直接 `resume` 会导致两个口都通信失败，需要复位重跑并等主机重新枚举。
