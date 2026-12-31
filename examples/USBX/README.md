<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief Eclipse ThreadX USBX 设备示例总索引、WCH 端口约束及 Host/OTG/SD 卡说明。 -->

# USBX 示例集合（`examples/USBX/`）

本目录收录 19 个 USBX 6.5.2 设备侧示例。各示例通过 `UINT example_init(void)` 创建工作线程，在线程中启动协议栈与设备控制器驱动（DCD）。查看等时收发和 Windows 逐包结果，见 [IsoLoopback](Device/IsoLoopback/README.md)。测量 CDC ACM 和 WinUSB 的读写速度，见[吞吐测试与 Windows 上位机](Performance/ThroughputBench/README.md)。

Audio 和 Video 共用 [Windows 音视频上位机](host/README.md)。对 IsoLoopback、Audio 和 Video 做多轮收发、连续采集或结果复核时，使用 [USBX 等时测试工程](../../tests/usbx/README.md)。

## 实板验证范围

H417 P2 的 V5F 上单独验证了四个示例。[ThroughputBench](Performance/ThroughputBench/README.md) 分别测 CDC ACM 和 WinUSB 的单向速率及数据完整性。[MultiCdc](Composite/MultiCdc/README.md) 验证各串口的 DTR 开关和并发回显。[WinUsbMultiBulk](Device/WinUsbMultiBulk/README.md) 验证七路并发和隔离，轮流让一路停读时，其余六路仍能回显。[WinUsbSerial](Device/WinUsbSerial/README.md) 增加独立 DTR 和变长收发，配套 Windows 调试助手。下方 V3F 统计只涵盖原有设备与复合设备示例。

CH592F 的[全速 CDC ACM 回显](Device/CdcAcmEcho/README.md#ch592f)从应用 Flash 启动。Windows 主机已验证枚举、64 B 整包往返、跨缓冲区收发和大块回显。

CH585M 的 [P1 全速或 P4 高速 CDC ACM 回显](Device/CdcAcmEcho/README.md#ch585m)各用一份镜像。从 SRAM 运行时，两个口都通过了枚举、整包往返和大块数据回显测试。

CH32X315MCU6 的 [P1 高速 CDC ACM 回显](Device/CdcAcmEcho/README.md#ch32x315mcu6)已在 SRAM 中通过实板验证。

CH32H417QEU6 的 V3F 单核纯 M 态分批完成了 14 个示例的主机端检查。**13 个通过对应功能短测，PowerAndDescriptors 部分验证**。单类设备使用 P1 全速口，三种复合设备使用 P2 高速口。下表仅列已验证功能，不覆盖其他板型、速率、运行核或长期稳定性。

| 端口 | 已验证功能 | 限制 |
| --- | --- | --- |
| P1 | CDC ACM 与 WinUSB 的短包、整包和跨包回显 | WinUSB 读请求应按预期回显长度提交 |
| P1 | 键盘按下和释放、三种锁定键 LED 回报、鼠标相对位移、Vendor HID 双向 32 B 报告 | 未单独验证 Vendor HID 的 Feature 控制报告。键鼠会直接产生主机输入 |
| P1 | 两种 MSC 磁盘的预置文件读取、DFU 下载后上传比对 | 均使用 RAM。单类 MSC 未专门验证主机写入，DFU 不写片内 Flash |
| P1 | 16 kHz 单声道 PCM 合成信号和 160×120 YUY2、5 fps 灰度条取流 | 历史实测只覆盖 H417 P1 的等时 IN |
| P1 | 电源描述符、CDC 状态查询、保持供电时重连的挂起与恢复事件 | 未观察到主机空闲挂起和远程唤醒授权，DCD 未实现主动唤醒 |
| P2 | CDC + HID 的回显与累计计数、CDC 回显期间的 MSC RAM 盘文件写读、双 CDC 并发和独立回显 | 三种复合设备均需 USBHS 控制器，不能选择 P1 或 V317 P6 |

CH32V317WCU6 的 P4/P6 有 [CDC 与 WinUSB 回显实测](../../docs/usbx.md)。当前复合示例在 V317 上仅按 P4 构建，H417 的测试结果不能直接用于判断 V317 的主机交互。板端日志可查看 `example_log_ring` 与 `example_log_head`，有调试串口时也可从串口读取。

## 等时传输的周期和带宽

看等时传输的实时性，要分清 USB 端点多久收发一包，以及上位机多久拿到一块数据。例如 Audio 每 1 ms 发一包，Windows 可以积累多包后再通知应用。视频每帧也要分多包传输。

| 示例 | USB 服务间隔 | 单向有效数据率 | 计算依据 |
| --- | --- | ---: | --- |
| [Audio](Device/Audio/README.md#音频交付间隔实测) | 全速、高速均为 1 ms | 0.256 Mbps | 每包 32 B 单声道 PCM，高速实测与配置相符 |
| [IsoLoopback](Device/IsoLoopback/README.md#回显速率和往返时间) | 全速、高速均为 1 ms | 0.512 Mbps | 每个方向按每次传满 64 B 计算 |
| [Video](Device/Video/README.md#图像数据率) | 高速 0.5 ms | 约 4.608 Mbps | 实测每秒约 15 帧，每帧 38,400 B，不计 UVC 包头 |

每个服务间隔传一包时，单向数据率等于每包平均有效字节数乘以 8，再除以服务间隔（秒）。`wMaxPacketSize` 只规定包长上限。全速以 1 ms 为一帧，高速以 125 µs 为一个微帧，服务间隔为 `2^(bInterval - 1)` 个帧或微帧。

**单端点理论上限**按 `bInterval = 1`、每个间隔都传满一包计算。支持 1023 B 包的[全速端点](../../ports/usbx/usbfs/README.md#等时端点)为 8.184 Mbps。[当前高速驱动](../../ports/usbx/usbhs/README.md#等时端点)每微帧只处理一次事务，按 1024 B 计算为 65.536 Mbps。两项均未做满带宽实测。实际可用包长还取决于控制器、端点和缓冲区配置。

主机为[等时传输](https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/transfer-data-to-isochronous-endpoints)周期性安排总线时间，出错后不重传。检查连续性时还要核对包序号、采样位置或帧时间戳。

## 公共辅助层

| 文件 | 职责 |
| --- | --- |
| [common/ux_example_common.h](common/ux_example_common.h) | USB 2.0 描述符构造宏（`UX_EX_LE16`/`UX_EX_DEVICE_DESC`/`UX_EX_IAD_DESC` 等）、`WCH_USBHS_DMA` 与对齐修饰、平台自适应栈/超时常量及状态快照接口 |
| [common/ux_example_common.c](common/ux_example_common.c) | `ux_example_stack_start()`（按 `WCH_USBX_FS` 自动切换全速/双速框架）、`ux_example_dcd_start()`（封装 WCH USBFS/USBHS 启动及 H417 P2 5 秒调试窗口）与 `ux_example_device_change_callback()` |
| [common/ux_winusb_ms.h](common/ux_winusb_ms.h) | 单接口 WinUSB 回显和吞吐测试共用的 Microsoft OS 1.0 描述符及回调 |

移植至其他控制器时，除替换 DCD 启动函数外，还需重新核对端点方向、包长、DMA 可见区域、缓存一致性、类缓冲和等时传输支持。

## 示例总表（共 19 个）

### Performance 吞吐测试（1 个）

[Performance/ThroughputBench](Performance/ThroughputBench/README.md) 提供 CDC ACM 和 WinUSB 两份固件。用同一个 Windows 上位机分别测写入、读取和回显。调整每笔请求大小、排队深度或设备端 DMA 缓冲区，见[传输大小和缓冲区配置](Performance/ThroughputBench/README.md#调整传输大小和缓冲区)。

### Device 单类设备（14 个）

| 示例路径 | 设备类 / 协议 | 关键能力 | WCH 推荐端口与说明 |
| --- | --- | --- | --- |
| [Device/CdcAcmEcho](Device/CdcAcmEcho/README.md) | CDC ACM | 零拷贝双线程并行回显、会话代次隔离、线路参数回调 | CH592F USBFS、CH585M P1/P4、X315 P1、V317 P4/P6、H417 P1/P2 |
| [Device/HidKeyboard](Device/HidKeyboard/README.md) | HID Boot Keyboard | 63 B 报告描述符，8 B 按下与释放报告，接收 LED 状态 | 优先 H417 P1 |
| [Device/HidMouse](Device/HidMouse/README.md) | HID Boot Mouse | 4 B 相对位移报告，按键和滚轮始终为 0 | 优先 H417 P1 |
| [Device/HidCustom](Device/HidCustom/README.md) | Custom Vendor HID | 32 B 双向报告，OUT 端点最大包长 64 B，IN 为 32 B | 优先 H417 P1 |
| [Device/MscRamDisk](Device/MscRamDisk/README.md) | MSC BOT / SCSI | 预格式化 FAT12 RAM 磁盘（含 `README.TXT`，V317 8 KiB / H417 32 KiB） | 推荐 V317 P6 / H417 P1（USBFS）¹ |
| [Device/MscFlashDisk](Device/MscFlashDisk/README.md) | MSC BOT + Flash 分层 | `ux_msc_flash_ops_t` 块抽象 + 4 KiB 擦除块 NOR 物理规则模拟 | 推荐 V317 P6 / H417 P1（USBFS）¹ |
| [Device/Audio](Device/Audio/README.md) | Audio 1.0 (UAC 1.0) | 16 kHz、16 位单声道麦克风，32 B/ms | 全速、高速 EP1 IN² |
| [Device/Video](Device/Video/README.md) | Video (UVC 1.1) | 160×120 YUY2 灰度条，按端点容量和协商速度选 1、5 或 15 fps | USBFS EP3 IN，USBHS EP1 IN² |
| [Device/IsoLoopback](Device/IsoLoopback/README.md) | WinUSB 等时回显 | 每毫秒每方向最多 64 B，附 Windows 收发脚本 | 全速、高速 EP2 OUT 和 EP1 IN² |
| [Device/Dfu](Device/Dfu/README.md) | DFU 1.1 | EP0 按 128 B 分块写入 RAM、计算 IEEE CRC-32、主机回读比对 | V317 P4/P6、H417 P1/P2，Windows 使用系统自带 WinUSB |
| [Device/WinUsbBulk](Device/WinUsbBulk/README.md) | Custom WinUSB Bulk | Microsoft OS 1.0（WCID + GUID）免驱识别、零拷贝双线程回显 | V317 P4/P6、H417 P1/P2 |
| [Device/WinUsbMultiBulk](Device/WinUsbMultiBulk/README.md) | WinUSB 七路批量回显 | 单接口、七对独立 IN/OUT，附 Windows 收发脚本 | H417 P2，`dual-usbx-multi-winusb` |
| [Device/WinUsbSerial](Device/WinUsbSerial/README.md) | WinUSB 七路类串口 | 各路独立 DTR、变长收发，附 Windows 调试助手、DLL 与 Python 接口 | H417 P2，`dual-usbx-winusb-serial` |
| [Device/PowerAndDescriptors](Device/PowerAndDescriptors/README.md) | 完整描述符 + 电源 | 自供电 + 远程唤醒属性（`0xE0`）、6 组字符串、Suspend/Resume 与 `host_wakeup` | V317 P4/P6、H417 P1/P2（RWU 需 DCD 扩展³） |

### Composite 复合设备（4 个）

| 示例路径 | 组合功能 | 接口 / 端点数 | WCH 端口兼容说明 |
| --- | --- | --- | --- |
| [Composite/CdcHid](Composite/CdcHid/README.md) | CDC ACM + Vendor HID | 3 接口 / 4 端点（1 OUT + 3 IN） | H417 P2、V317 P4（USBHS）⁴ |
| [Composite/CdcMsc](Composite/CdcMsc/README.md) | CDC ACM + MSC RAM Disk | 3 接口 / 5 端点（2 OUT + 3 IN） | H417 P2、V317 P4（USBHS）⁴ |
| [Composite/DualCdc](Composite/DualCdc/README.md) | 双路 CDC ACM 虚拟串口 | 4 接口 / 6 端点（2 OUT + 4 IN） | H417 P2、V317 P4（USBHS）⁴ |
| [Composite/MultiCdc](Composite/MultiCdc/README.md) | 七路 CDC ACM，按各自的 DTR 开关回显 | 14 接口 / 21 个端点地址（7 OUT + 14 IN） | H417 P2，`dual-usbx-multi-cdc` |

## WCH 硬件端口、引脚与 DCD 边界说明

下表按已有评估板预设列出常用端口。其他封装的等时设备口、时钟和接线见[控制器与引脚表](../../ports/usbx/README.md#等时传输)。能选等时示例的目标不一定能选其他设备类。

| 目标芯片 | USB 端口 | 引脚与时钟要点 | 现有 DCD 能力边界 |
| --- | --- | --- | --- |
| **CH592F** | USBFS（`single-usbx-ch592f-fs`） | [PB10 接 D−，PB11 接 D+](../../boards/single/ch592/README.md)，系统时钟 60 MHz | CDC ACM、等时收发，每包最多 64 B |
| **CH585M** | P1（USBFS）或 P4（USBHS） | P1 单缓冲 DMA，P4 支持突发 DMA。批量接收使用 [TMR2 检测空闲](../../soc/ch5xx/README.md) | 两口均有等时收发，[连续回显](Device/CdcAcmEcho/README.md#连续回显)仅限 P4 |
| **CH32X315MCU6** | P1（USBHS，`single-usbx-x315`） | 批量传输的 EP1 OUT 和 EP2 IN 使用突发 DMA，TIM2 检测空闲 | CDC ACM、等时收发，空闲时禁用 `WFI` |
| **CH32V317WCU6** | P4（USBHS，`single-usbx-v317`） | CDC ACM 回显默认用 [TIM2 检测空闲](../../soc/ch32v317/README.md)。等时收发关闭双缓冲 | 端点号最大 15，每个编号只占一个方向 |
| **CH32V317WCU6** | P6（USBFS，`single-usbx-v317-fs`） | 48 MHz 时钟，单缓冲 DMA | EP1～EP3，EP3 支持长等时包 |
| **CH32H417QEU6** | P1（USBFS，`dual-usbx-fs`） | V3F 单核运行，TIM6 做批量满包空闲交付 | EP1～EP3，EP3 支持长等时包 |
| **CH32H417QEU6** | P2（USBHS，`dual-usbx-hs` 或[连续回显](Device/CdcAcmEcho/README.md#连续回显)预设 `dual-usbx-hs-stream`） | 与调试口共用 **PB8/PB9**，启动延时 5 秒。V5F 的静态 DMA 缓冲须用 `WCH_USBHS_DMA` 放入 `.usb_dma` | EP1～EP7 支持等时收发。批量 EP1 OUT 和 EP2 IN 支持 60 KiB 突发 DMA。WinUsbMultiBulk、WinUsbSerial 和 MultiCdc 使用 EP1～EP7 双向收发，MultiCdc 另用 EP9～EP15 作为通知地址 |

**上表脚注说明：**
1. **MSC 的命令块接收**　[构建脚本](../../cmake/usbx.cmake) 在构建目录生成 USBX 存储线程副本，以协商的 OUT 最大包长接收 CBW。全速预留 64 B，高速预留 512 B。仅接受长度为 31 B 的有效 CBW。
2. **等时传输**　Audio、Video 和 IsoLoopback 都用 Alt 0 关闭流，Alt 1 开流。切换控制器时沿用同一份示例代码，按[全速](../../ports/usbx/usbfs/README.md#等时端点)或[高速](../../ports/usbx/usbhs/README.md#等时端点)的限制配置端点。
3. **挂起与唤醒**　控制线程根据总线状态向应用通知挂起和恢复。当前 DCD 未实现主动驱动总线 K 态的远程唤醒。
4. **复合设备端点预算**　USBFS 仅开放 EP1～EP3，配置复合设备时 CMake 会拒绝 `WCH_USBX_PORT=FS`。CdcHid 使用 EP4 IN，DualCdc 和 CdcMsc 使用 EP4 OUT。H417 先断开 P2，通过 P3 烧录并回读。停止调试并断开 P3 后再接 P2，复位后等待 5 秒。重新调试前先拔掉 P2。

## 关于 USB Host / OTG / MSC SD Card 的现状与扩展路径

本仓库仅提供 Device 模式。若需扩展到主机、双角色或 SD 卡，可按以下步骤核对依赖。

1. **USBX Host（主机模式）**
   - [设备公共配置](../../configs/ux_user.h)定义了 `UX_DEVICE_SIDE_ONLY`。[构建脚本](../../cmake/usbx.cmake)编入设备栈 `ux_device_stack_*.c` 和设备类 `usbx_device_classes`。仓库尚未实现 WCH USBHS 和 USBFS 的主机控制器驱动（HCD）。
   - **后续接入步骤**：
     1. 取消 `UX_DEVICE_SIDE_ONLY`，在 `cmake/usbx.cmake` 中编入 `common/core/src/ux_host_stack_*.c` 及所需主机类（`common/usbx_host_classes/src/ux_host_class_{hub,hid,cdc_acm,storage}_*.c`）。
     2. 在 `ports/usbx/` 下参考 CH32V307EVT-3.22 或 CH32H417EVT-1.81 的 USB Host 例程实现 WCH HCD，处理传输、端口状态、复位、根集线器插拔检测与帧调度。
     3. 在板级电路确认 **VBUS 5 V 对外升压/限流供电**（部分评估板默认仅做受电端，缺少 VBUS 供电开关）。
2. **USB OTG（双角色 HNP/SRP）**
   - **现状**：需要同时启用 Device Stack + Host Stack + `UX_OTG_SUPPORT`，并配合具备 ID 引脚检测与可控 VBUS 电源开关的硬件板型及 OTG 角色切换驱动。当前评估板与端口仅支持纯 Device 模式。
3. **MSC SD Card（SD 卡读卡器）**
   - **现状**：本仓当前聚焦片上及标准 SPI NOR 存储验证，未内置针对特定开发板卡槽的 SDIO/SPI SDHC 块驱动。
   - **接入方式**　参考 [Device/MscFlashDisk](Device/MscFlashDisk/README.md) 的 `ux_msc_flash_ops_t`，实现容量查询、512 B 扇区读写、同步、插拔及出错处理。接入已有数据的介质前先移除 RAM 示例启动时的格式化步骤。

## 快速构建示例

```powershell
# CH32V317 P4 高速 CDC ACM
python tools/fetch.py --target ch32v317wcu6 --usbx
cmake --preset single-usbx-v317
cmake --build --preset single-usbx-v317

# CH32H417 V3F 单核，P1 全速 Vendor HID
python tools/fetch.py --target ch32h417qeu6 --usbx
cmake --preset dual-usbx-fs -B build/examples/ux-hid-cust-h417 -DWCH_EXAMPLE=USBX/Device/HidCustom
cmake --build build/examples/ux-hid-cust-h417 --target v3f

# CH32H417 V3F 单核，P2 高速 CDC + HID
cmake --preset dual-usbx-composite
cmake --build --preset dual-usbx-composite --target v3f

# CH32H417 P2 七路虚拟串口，各自用 DTR 控制回显
cmake --preset dual-usbx-multi-cdc
cmake --build --preset dual-usbx-multi-cdc

# CH32H417 P2 单接口 WinUSB，七对批量端点
cmake --preset dual-usbx-multi-winusb
cmake --build --preset dual-usbx-multi-winusb

# CH32H417 P2 七路 WinUSB 类串口，各路独立开关回显
cmake --preset dual-usbx-winusb-serial
cmake --build --preset dual-usbx-winusb-serial
```
