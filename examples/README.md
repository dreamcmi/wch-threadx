<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief Eclipse ThreadX 六大组件的示例索引、构建方法和实板验证范围。 -->

# Eclipse ThreadX 全家桶示例集合（`examples/`）

本目录收录六个组件的 **175 个独立 C11 示例**。用 `-DWCH_EXAMPLE=<组件>/<分类>/<示例>` 选择应用。各示例提供 `UINT example_init(void)` 入口，板级代码和[平台适配层](platform/README.md)负责启动、时钟、日志与 `tx_application_define()`。

构建前请查看示例目录下的硬件要求。可用镜像取决于芯片、运行核、内存和外设。已在开发板上运行的配置见[实板验证范围](#实板验证范围)。

---

## 目录结构

```text
examples/
├── common/                 # 跨组件公共层（日志、断言、防回绕时间工具、平台抽象头）
│   ├── include/            # example_common.h / log / assert / time / platform
│   └── src/                # 轻量无堆格式化日志、状态码映射与时间换算实现
├── platform/               # 平台适配层
│   ├── wch/                # WCH 青稞单核/双核实现（tx_application_define、日志、周期计时、PFIC IRQ 14 软中断）
│   └── README.md           # WCH 实现说明与 ARM Cortex-M / STM32CubeMX 移植指南
├── ThreadX/                # 72 个示例（含 Thread/Scheduler/Semaphore/Mutex/Queue/EventFlags/BytePool/BlockPool/Timer/Interrupt/Performance/Platform）
├── TraceX/                 # 10 个示例（Basic/Thread/Interrupt/UserEvent/Performance + PC 端 TraceX GUI 导出说明）
├── FileX/                  # 24 个示例（Media/File/Directory/Cache/FaultTolerance/Storage）
├── LevelX/                 # 12 个示例（NOR/NAND/FileX 联合文件系统，含 RAM 模拟与 WCH 真实 NOR）
├── NetX/                   # 38 个示例（IP/PacketPool/ARP/ICMP/TCP/UDP/DHCP/DNS/mDNS/MQTT/HTTP/HTTPS/TLS/SNTP/FTP/TFTP/IPv6/Crypto/Performance）
├── USBX/                   # 19 个示例，含等时收发、七路 WinUSB 类串口和配套上位机
└── README.md               # 本总索引与验证状态记录
```

---

## 组件总览与子索引

| 组件 | 示例数 | 详细索引 | 核心覆盖范围 | 配套配置与文档 |
| --- | ---: | --- | --- | --- |
| **ThreadX** | 72 | [ThreadX/README.md](ThreadX/README.md) | 线程生命周期、调度与抢占阈值、信号量、互斥量、消息队列与零拷贝、事件标志组、字节/块内存池、软定时器与 Tick 溢出、真实 PFIC 软中断、性能统计、WCH M/U 用户态与双核 AMP | [docs/threadx.md](../docs/threadx.md)、[docs/user-mode.md](../docs/user-mode.md) |
| **TraceX** | 10 | [TraceX/README.md](TraceX/README.md) | MCU 端事件追踪启停、缓冲满通知、事件过滤、`.trx` 内存/串口导出、线程切换/反转/同步原语/ISR/自定义事件/延迟剖析与 PC 端 TraceX GUI 使用指南 | [docs/tracex.md](../docs/tracex.md) |
| **FileX** | 24 | [FileX/README.md](FileX/README.md) | 介质初始化/格式化/空间查询、文件读写/追加/定位/截断/属性/时间戳/LFN/多线程访问、连续日志/循环日志/分块传输、目录操作、扇区缓存刷新、故障容错（`FX_ENABLE_FAULT_TOLERANT`）、RAM Disk、WCH 真实 NOR 与模拟 NAND | [docs/filex.md](../docs/filex.md) |
| **LevelX** | 12 | [LevelX/README.md](LevelX/README.md) | NOR 初始化/扇区读写释放/磨损均衡/掉电恢复/WCH 片内与 SPI 驱动分层、NAND 读写释放/坏块与 256B ECC 纠错/磨损均衡、RAM 模拟器、FileX+LevelX NOR/NAND 联合卷 | [docs/levelx.md](../docs/levelx.md) |
| **NetX Duo** | 38 | [NetX/README.md](NetX/README.md) | 静态 IPv4、链路状态恢复、字节序、PacketPool 全生命周期、ARP、ICMP Ping、TCP（客户端/服务端/多连接/分段重组/重连）、UDP（客户端/服务端/广播/IGMP 组播）、DHCP、DNS、mDNS、MQTT（含 QoS/遗嘱/保留/重连/TLS）、HTTP/HTTPS 客户端与服务端、TLS 会话与证书校验、SNTP、FTP/TFTP、IPv6、独立 Crypto 与直连吞吐回显 | [docs/netxduo.md](../docs/netxduo.md) |
| **USBX** | 19 | [USBX/README.md](USBX/README.md) | Device（CDC ACM、HID、MSC RAM 盘与模拟 NOR、音视频、[等时回显](USBX/Device/IsoLoopback/README.md)、DFU、WinUSB、[七路 WinUSB](USBX/Device/WinUsbMultiBulk/README.md)、[WinUSB 类串口](USBX/Device/WinUsbSerial/README.md)、描述符与电源状态）、Composite（CDC+HID、CDC+MSC、双 CDC、[七路 CDC](USBX/Composite/MultiCdc/README.md)）和 [Performance 吞吐测试](USBX/Performance/ThroughputBench/README.md) | [docs/usbx.md](../docs/usbx.md) |
| **合计** | **175** | — | 六大组件全部常用功能、公共辅助层与跨平台适配接口 | [platform/README.md](platform/README.md) |

---

## 官方中间件基准版本（锁定于 [manifests/versions.cmake](../manifests/versions.cmake)）

| 组件 | 官方发布标签 | Git Commit |
| --- | --- | --- |
| Eclipse ThreadX | `v6.5.2.202603b_rel` | `b2868c3d2849aab95d04cedcf8885d3f81798c86` |
| Eclipse NetX Duo（含 Addons / NetX Secure / Crypto） | `v6.5.2.202603b_rel` | `c690f59f9a5195c465153e90ef56b865337a8a62` |
| Eclipse USBX | `v6.5.2.202603_rel` | `d947676a22b9e0aa569bab818e592b1b75a685d3` |
| Eclipse FileX | `v6.5.2.202603_rel` | `cdc7a593d0555cdfcfb6181341daad2df1524b23` |
| Eclipse LevelX | `v6.5.2.202603_rel` | `d00483d4d457550704fe136595ea133715c93f9f` |

> 上游源码通过 `python tools/fetch.py` 下载并执行 SHA-256 校验，原样保存在 `third_party/` 下不作修改。

---

## 快速构建与示例切换

在仓库根目录执行。首次使用先按[工程入口](../README.md)拉取目标 EVT 和所需中间件。下面的 V307RC 和 H417 网络示例分别需要 `python tools/fetch.py --target ch32v307rct6` 和 `python tools/fetch.py --target ch32h417qeu6 --netx`。

```powershell
# 1. 构建 V307RC 队列示例
cmake -G Ninja -B build/examples/demo --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Queue/ZeroCopy
cmake --build build/examples/demo

# 2. 使用预设构建（常用预设见 CMakePresets.json）
cmake --preset single-release -DWCH_EXAMPLE=ThreadX/Semaphore/IsrSync
cmake --build --preset single-release

cmake --preset dual-release -DWCH_EXAMPLE=NetX/TCP/Server
cmake --build --preset dual-release

# 3. 其他配置示例，选一个配置后用 cmake --build --preset 同名预设构建
cmake --preset single-trace            # TraceX 事件追踪（CH32V307VC）
cmake --preset single-filex            # FileX RAM 盘（CH32V307RC）
cmake --preset single-levelx-ram       # LevelX NOR 磨损均衡 RAM 模拟（CH32V307RC）
cmake --preset single-levelx-v307-spi  # FileX + LevelX 真实 SPI W25Q16 NOR（CH32V307RC）
cmake --preset single-netx-ram         # NetX Duo 官方 RAM 虚拟驱动（无网口依赖）
cmake --preset dual-netx-https         # NetX Duo HTTPS Server（CH32H417 V5F + AMP）
cmake --preset single-usbx-v317        # USBX 高速 CDC ACM 回显（CH32V317 P4）
cmake --preset dual-usbx-composite     # USBX 复合设备 CDC+HID（CH32H417 P2）
cmake --preset dual-usbx-multi-cdc     # 七路 CDC ACM，各自用 DTR 控制回显（CH32H417 P2）
cmake --preset dual-usbx-multi-winusb  # WinUSB 单接口，七对批量端点（CH32H417 P2）
cmake --preset dual-usbx-winusb-serial # WinUSB 七路独立 DTR 和类串口收发（CH32H417 P2）
```

### 兼容短名称别名（[cmake/examples.cmake](../cmake/examples.cmake)）

| 短名称 | 映射目标示例 |
| --- | --- |
| `auto` | 纯 M 态默认 `ThreadX/Thread/SingleThread`；`WCH_USER_MODE=ON` 时默认 `ThreadX/Platform/UserMode` |
| `basic` / `timer` / `queue` | `ThreadX/Thread/SingleThread` / `ThreadX/Timer/NotifyThread` / `ThreadX/Queue/ProducerConsumer` |
| `user_mode` / `amp` | `ThreadX/Platform/UserMode` / `ThreadX/Platform/DualCoreAMP` |
| `filex` / `levelx` | `FileX/Storage/RamDisk` / `LevelX/FileX/NorFileSystem` |
| `netx` / `netx_crypto` | `NetX/Performance/ThroughputBench` / `NetX/Crypto/Standalone` |
| `usbx` | `USBX/Device/CdcAcmEcho`（`WCH_USBX_WINUSB=ON` 时映射为 `USBX/Device/WinUsbBulk`） |

---

## 实板验证范围

下表保留原 170 项的统计口径。[等时回显](USBX/Device/IsoLoopback/README.md)已在 H417 P1 全速和 P2 高速下逐包核对双向收发。

另有四项在 H417 P2 的 V5F 上单独验证。[USBX 吞吐测试](USBX/Performance/ThroughputBench/README.md)按方向检查 CDC ACM 和 WinUSB 的数据完整性与速率，[七路 CDC](USBX/Composite/MultiCdc/README.md)检查各口独立控制 DTR 和并发回显，[七路 WinUSB](USBX/Device/WinUsbMultiBulk/README.md)检查并发回显、通道隔离和单路停读后的恢复，[WinUSB 类串口](USBX/Device/WinUsbSerial/README.md)检查七路字节流、独立 DTR 和串口参数。

截至 2026-12-29，CH32H417QEU6 上的 170 个示例均有编译链接和上板记录。按示例合并各轮结果，**169 项至少一次达到短时功能测试要求，1 项仅部分验证**。修复后集中复测了 49 项，其中 48 项达标。随后在 P1 追加测试键盘、鼠标和电源管理，确认了键盘输入与 LED 状态以及鼠标位移。公共代码变更后未全量重跑。下表仅统计实际运行的配置，不涵盖其他芯片、全部核组合或长时间稳定性。

| 组件 | H417 累计短测达标 | 实测配置和限制 |
| --- | ---: | --- |
| [ThreadX](ThreadX/README.md) | 72/72 | 常规示例使用 V3F。用户态示例开启 M/U 与 PMP，双核 AMP 示例核对两核握手进度 |
| [TraceX](TraceX/README.md) | 10/10 | V3F 上检查 MCU 事件记录。PC 端 TraceX GUI 打开实板导出文件仍待验证 |
| [FileX](FileX/README.md) | 24/24 | V5F 上运行 RAM 盘、模拟 NAND 和片内 NOR 示例。未接入 SD 卡 |
| [LevelX](LevelX/README.md) | 12/12 | V5F 上运行 RAM 模拟 NOR/NAND 和片内 NOR 示例。坏块、ECC 和掉电恢复使用模拟介质 |
| [NetX Duo](NetX/README.md) | 38/38 | V5F 上运行。网络交互经片上 ETH 直连 NUCLEO-H563ZI，字节序、包池和独立加密在板内自检 |
| [USBX](USBX/README.md) | 13/14 | V3F。音视频在 P1 全速验证等时 IN，三种复合设备在 P2 高速验证。DFU 仅写 RAM，MSC Flash 盘使用模拟 NOR |

仅 [PowerAndDescriptors](USBX/Device/PowerAndDescriptors/README.md) 仍为部分验证。已核对描述符、CDC 状态查询，以及 P3 保持供电时拔插 P1 产生的挂起、恢复与重新配置事件。未观察到主机空闲挂起，主机未授权远程唤醒，当前 USBFS 驱动也未实现主动唤醒。

**源地 CH32V307RCT6** 另测了 24 个 FileX 和 12 个 LevelX 示例，36 个示例共 40 个配置均达到短测要求。34 个配置采用 RAM 介质，另 6 个配置分别在片内 NOR 和外接 SPI W25Q16 上运行 [NorFlash](FileX/Storage/NorFlash/README.md)、[NorFileSystem](LevelX/FileX/NorFileSystem/README.md) 和 [DriverAdapter](LevelX/NOR/DriverAdapter/README.md)。实测使用重定位镜像和调试器复位启动，零地址镜像仅构建校验。未做物理断电、真实 NAND 或擦写寿命试验。

运行真实 NOR 示例前，先核对分区并备份数据。H417 选择 `-DWCH_LEVELX_MEDIA=INTERNAL` 并使用 V5F 单核纯 M 态。V307RC 上直接操作扇区的 `DriverAdapter` 需要独立空白介质或分区，请勿覆盖 FileX 卷。
