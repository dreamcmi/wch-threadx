<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief WCH 青稞 RISC-V ThreadX 移植工程简介、组件文档入口、支持进度与快速上手。 -->

# WCH RISC-V 上的 Eclipse ThreadX

面向沁恒（WCH）32 位青稞（QingKe）RISC-V 单片机的 Eclipse ThreadX（`v6.5.2.202603b_rel`）移植工程。一套[青稞内核端口](ports/threadx/qingke/README.md)覆盖 32 寄存器（`i/`，RV32I/F）和 16 寄存器（`e/`，RV32E），支持单核与 H417 双核 AMP，可选硬浮点、M/U 用户态和 PMP。

[目标清单](manifests/targets.json)登记了 164 个料号，用 CMake + Ninja 管理依赖拉取（含 SHA-256 校验）、双核镜像合并和 MounRiver Studio 3 工程导出，不修改 `third_party/` 原件。

## 已适配组件文档

每个组件的适配情况、实测结果和手动移植方法都单独写在 [docs/](docs/README.md) 下：

| 组件 | 文档 | 当前状态 |
| --- | --- | --- |
| ThreadX 内核 | [docs/threadx.md](docs/threadx.md) | 164 个料号通过历史离线构建和仿真，13 块实板（含双核 H417、2 KiB RAM V003）主回归通过；另见 [M/U 与 PMP 指南](docs/user-mode.md) |
| TraceX | [docs/tracex.md](docs/tracex.md) | 已接入单核、双核及中间件，支持节拍计数器与序号两种时间戳，离线 TML 解析和 V317 实板抓取通过 |
| FileX 文件系统 | [filex.md](docs/filex.md) | V317 的 8 KiB FAT12 RAM 盘已上板，V203 的 4 KiB RAM 盘已通过仿真。V307RC 可选片内或外部 Flash。H417QEU6 已验证[片内 Flash](boards/dual/README.md#片内-flash-存储分区) 中的文件写入、复位读回和重新挂载 |
| LevelX 磨损均衡 | [levelx.md](docs/levelx.md) | V307RC 开发板的片内 Flash 和 SPI Flash 已验证复位后读回、覆盖写和块回收。96 MHz 下连续覆写分别为 [24.9 和 69.3 KiB/s](docs/levelx.md#v307rc-实测) |
| NetX Duo | [docs/netxduo.md](docs/netxduo.md) | CH32V307（10M）、CH32V317（100M）与双核 CH32H417（100M，V3F/V5F/AMP）共用驱动，V317 实测 TCP 92.9 Mbps / UDP 94.8 Mbps，H417 双核 AMP 长流回显实测 TCP 93.9 Mbps / UDP 94.8 Mbps |
| NetX Duo Addons、NetX Secure、NetX Crypto | [NetX Duo 示例集](examples/NetX/README.md) | 覆盖 IPv4/IPv6、ARP/ICMP、TCP/UDP、DHCP、DNS、mDNS、MQTT、HTTP/HTTPS、TLS、SNTP、FTP/TFTP、独立 Crypto 与吞吐基准（38 个独立示例） |
| USBX | [docs/usbx.md](docs/usbx.md) | CH32H417 P1 全速（V3F）、[P2 高速](docs/usbx.md#p2-winusb-单向实测)（V3F 或 V5F），CH32V317 P4 高速或 P6 全速。[CH32X315 P1 高速](docs/usbx.md#x315-p1-高速-cdc-acm)、[CH585M P1 全速或 P4 高速](docs/usbx.md#ch585m-全速和高速-cdc-acm) 和 [CH592F 全速](docs/usbx.md#ch592f-全速-cdc-acm)支持 CDC ACM 回显。H417 的原 14 项中 13 项通过主机短测，电源管理部分验证。另有 [P2 吞吐测试与 Windows 上位机](examples/USBX/Performance/ThroughputBench/README.md) |

## 内核支持进度

当前登记 164 个可构建目标（159 单核 + 5 双核），历史离线回归覆盖全部 164 个目标的 Debug / Release 构建、镜像校验与反汇编检查，并跑通 4,428 次官方用例仿真。13 块开发板（1 块双核 + 12 块单核，覆盖 9/13 组内核架构）已完成真机主回归，其中 12 块单核合计 68 组、239 轮、5,685,553 拍零异常。各系列 EVT、时钟与定时器的对照表见 [docs/threadx.md](docs/threadx.md)，待补型号和后续计划见 [ROADMAP.md](ROADMAP.md)。

| 内核 / 模式 | 端口与 ABI | 涵盖芯片系列 | 目标数 | 构建与仿真 | 真机实板 |
| --- | --- | --- | ---: | --- | --- |
| V3F + V5F（双核） | `i/`，`rv32imafc` / 整数可选 | CH32H415 / H416 / H417 | 5 | 5/5 | 已上板（`CH32H417QEU6`） |
| V4F | `i/`，`rv32imac` / `rv32imafc` | CH32V303 / V305 / V307 / V317 | 15 | 15/15 | 已上板（`CH32V307VCT6`、`CH32V317WCU6`） |
| V4C | `i/`，`rv32imac / ilp32` | CH32L103 / M103 / V208 / X033 / X035 / CH591 / CH592 / CH643 | 30 | 30/30 | 已上板（`CH32X035G8U6`、`CH592F`、`CH32V208WBU6`） |
| V4A | `i/`，`rv32imac / ilp32` | CH582 / CH583 | 3 | 3/3 | 已上板（`CH582M`） |
| V3F | `i/`，`rv32imac` / `rv32imafc` | CH32X305 / X315 | 4 | 4/4 | 已上板（`CH32X315MCU6`） |
| V3C | `i/`，`rv32imc / ilp32` | CH570 / CH572 / CH581 / CH584～CH587 / CH595 / CH596 | 25 | 25/25 | 已上板（`CH572D`、`CH585M`） |
| V3A | `i/`，`rv32imac / ilp32` | CH32V103 / CH565 / CH569 / CH571 / CH573 | 14 | 14/14 | 已上板（`CH573F`） |
| V2A | `e/`，`rv32ec / ilp32e` | CH32V003 / CH641 | 8 | 8/8 | 已上板（`CH32V003F4P6`） |
| V2C | `e/`，`rv32ec_zmmul / ilp32e` | CH32M007 / V002 / V004～V007 | 26 | 26/26 | 待上板 |
| V3B | `i/`，`rv32imc / ilp32` | CH32M030 / V203CCT6 / V205 | 11 | 11/11 | 待上板 |
| V3V | `i/`，`rv32imac / ilp32`（标量） | CH32V407 / V467 | 7 | 7/7 | 待上板 |
| V4B | `i/`，`rv32imac / ilp32` | CH32V203（除 CCT6） | 12 | 12/12 | 已上板（`CH32V203G6U6`） |
| V4J | `i/`，`rv32imac / ilp32` | CH564 | 4 | 4/4 | 待上板 |
| **合计** | `i/` + `e/` | 22 份 EVT + 2 份 MRS3 模板 | **164** | **164/164** | **9/13 组已上板（13 块板）** |

## 先跑起来

环境需要 Windows x64、CMake 3.26+（Ninja）、Python 3.10+ 和 MounRiver Studio 3 自带的 WCH GCC 12，自定义工具路径见[工具说明](tools/README.md)。以下命令均在仓库根目录 PowerShell 执行：

```powershell
python -m pip install -r tools/requirements.txt
python tools/fetch.py --list-targets
```

### 单核内核示例

把 `$chip` 换成小写完整料号（如 `ch32v307vct6`、`ch32v003f4p6`、`ch592f`）：

```powershell
$chip = "ch32v307vct6"
$out = "build/examples/$chip-release"
python tools/fetch.py --target $chip
cmake --preset single-release -B $out -DWCH_TARGET=$chip
cmake --build $out
```

构建产物为 `$out/single.bin`，烧录见[原厂工具烧录](tools/README.md#用原厂工具烧录)。传 `-DWCH_EXAMPLE=<组件/分类/示例>`（如 `ThreadX/Queue/Basic`、`ThreadX/Timer/NotifyThread`，亦兼容 `basic|timer|queue`）切换示例，试 M/U + PMP 用 `single-user` 预设，全部 175 个示例见[示例总索引](examples/README.md)。

### 双核 H417 示例

```powershell
python tools/fetch.py
cmake --preset dual-release
cmake --build --preset dual-release
```

烧录时都从 Flash 0 地址写入：双核 AMP 用 `amp_pair.bin`，V5F 单核用 `v5f_pair.bin`，V3F 单核用 `v3f.bin`。传 `-DWCH_EXAMPLE=<组件/分类/示例>`（如 `ThreadX/Platform/DualCoreAMP`、`NetX/TCP/Server`，亦兼容 `basic|timer|queue|amp|netx`）切换示例，试 M/U 用 `dual-user`，试以太网用 `dual-netx`，细节见[示例总索引](examples/README.md)。

> [!WARNING]
> 单核和双核默认都用内核 SysTick 作为 1 kHz 时基。**进入内核后严禁再调用原厂 SDK 的 SysTick 延时函数（`Delay_Init` / `Delay_Us` / `Delay_Ms`，CH569 含 `mDelayuS` / `mDelaymS`）**，否则会破坏 SysTick 配置导致节拍停振。任务内延时用 `tx_thread_sleep()`；必须保留原厂延时时，通过 `-DWCH_TIM` 或 `-DWCH_V3F_TIM` / `-DWCH_V5F_TIM` 切回硬件定时器。

### 中间件示例

六个组件共 **175 个独立示例**，详见[示例总索引](examples/README.md)。验证等时回显、音频和视频请用 [USBX 测试工程与 Windows 上位机](tests/usbx/README.md)，接线前先查[各系列的设备口与引脚](ports/usbx/README.md#等时传输)。

- **FileX**（[24 个示例](examples/FileX/README.md)）按目标料号运行 `python tools/fetch.py --target <料号> --filex`，RAM 盘可编 `single-filex`（V307RC）、`single-filex-v317` 或 `dual-filex`（H417）。使用 LevelX 存储后端时改用下项的 `--levelx`。
- **LevelX**（[12 个示例](examples/LevelX/README.md)）运行 `python tools/fetch.py --target <料号> --levelx`。RAM 模拟编 `single-levelx-ram`（V307RC）或 `dual-levelx`（H417）。V307RC 真实片内或外部 W25Q16 NOR 编 `single-levelx-v307-internal` 或 `single-levelx-v307-spi`，先核对[分区](docs/levelx.md#分区和容量)。[V307RC 实测](docs/levelx.md#v307rc-实测)覆盖 FileX 和 LevelX 的 36 个示例。
- **NetX Duo**（[38 个示例](examples/NetX/README.md)）运行 `python tools/fetch.py --target <料号> --netx`，HTTP、HTTPS、FTP、TFTP 服务端另加 `--filex`。硬件以太网编 `single-netx`（V307VC 10M）、`single-netx-v317`（V317 100M）、`dual-netx` / `dual-netx-http` / `dual-netx-https` / `dual-netx-mqtt` / `dual-netx-tls` / `dual-netx-ipv6`（H417 100M），RAM 驱动编 `single-netx-ram`，独立 Crypto 编 `single-netx-crypto-v317` 或 `dual-netx-crypto`。详见 [docs/netxduo.md](docs/netxduo.md)。
- **USBX**（[19 个示例](examples/USBX/README.md)）运行 `python tools/fetch.py --target <料号> --usbx`。CH32H417 P1 全速选 `dual-usbx-fs` 或 `dual-usbx-fs-winusb`，P2 高速选 `dual-usbx-hs`、[`dual-usbx-hs-stream`](examples/USBX/Device/CdcAcmEcho/README.md#连续回显)、`dual-usbx-hs-winusb`、[七路 WinUSB `dual-usbx-multi-winusb`](examples/USBX/Device/WinUsbMultiBulk/README.md)、[WinUSB 类串口 `dual-usbx-winusb-serial`](examples/USBX/Device/WinUsbSerial/README.md)、`dual-usbx-composite` 或[七路串口回显 `dual-usbx-multi-cdc`](examples/USBX/Composite/MultiCdc/README.md)。CH32V317 按 [P4/P6 预设表](cmake/single/README.md#usbx-设备)选择单个设备口。CH32X315MCU6 的 P1 高速 CDC ACM 回显选 `single-usbx-x315`，主机持续异步读写时可选 `single-usbx-x315-stream`。[CH585M](examples/USBX/Device/CdcAcmEcho/README.md#ch585m) 的 P1 全速用 `single-usbx-ch585m-fs`，P4 高速用 `single-usbx-ch585m` 或 `single-usbx-ch585m-stream`。[CH592F 全速](examples/USBX/Device/CdcAcmEcho/README.md#ch592f)用 `single-usbx-ch592f-fs`。接线和实测范围见 [docs/usbx.md](docs/usbx.md)。
- **TraceX**（10 个示例，见 [examples/TraceX/](examples/TraceX/README.md)）：直接编 `single-trace` 或 `dual-trace`，或在任意已有示例上追加 `-DWCH_TRACE=ON`，导出 `.trx` 方法见 [docs/tracex.md](docs/tracex.md)。

## 目录一览

| 目录 | 说明 |
| --- | --- |
| [docs](docs/README.md) | 各组件的移植和使用说明、[M/U 指南](docs/user-mode.md)、[新增目标](docs/add-target.md) |
| [ports](ports/README.md) | ThreadX 青稞内核端口（`i/` 与 `e/`）和 NetX Duo / USBX 控制器驱动 |
| [soc](soc/README.md) | 芯片级节拍驱动、中断向量绑定、芯片配置表和双核 IPC / HSEM |
| [boards](boards/README.md) | 板级启动、时钟核对、串口、以太网与 USB 板级回调和故障现场 |
| [configs](configs/README.md) | `tx_user.h` 内存分档配置、默认定时器、`fx_user.h` 和 `ux_user.h` |
| [examples](examples/README.md) | 六大组件（ThreadX / TraceX / FileX / LevelX / NetX / USBX）独立示例集合与平台适配层 |
| [cmake](cmake/README.md)、[manifests](manifests/README.md) | 164 料号清单、依赖版本与 SHA-256 锁定、构建脚本 |
| [tools](tools/README.md) | 依赖拉取、单核构建准备、MRS3 工程导出与烧录说明 |

## 开源协议

仓库自写代码采用 [Apache-2.0](LICENSE) 协议。`third_party/` 下由脚本拉取的 Eclipse ThreadX、FileX、NetX Duo、USBX 及沁恒原厂 EVT、MRS3 模板沿用各自原有许可。
旧版 SSH 示例使用的 [wolfSSH](https://github.com/wolfSSL/wolfssh/releases/tag/v1.6.0-stable) 和 [wolfSSL](https://github.com/wolfSSL/wolfssl/releases/tag/v5.9.6-stable) 上游源码标明 GPL-3.0-or-later。当前示例预设不再引入这两个库。
