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
| FileX 文件系统 | [filex.md](docs/filex.md) | V317 的 8 KiB FAT12 RAM 盘已上板，V203 的 4 KiB RAM 盘已通过仿真。V307RC 可把文件保存在片内或外部 Flash |
| LevelX 磨损均衡 | [levelx.md](docs/levelx.md) | V307RC 开发板的片内 Flash 和 SPI Flash 已验证复位后读回、覆盖写和块回收。96 MHz 下连续覆写分别为 [24.9 和 69.3 KiB/s](docs/levelx.md#v307rc-实测) |
| NetX Duo | [docs/netxduo.md](docs/netxduo.md) | CH32V307（10M）、CH32V317（100M）与双核 CH32H417（100M，V3F/V5F/AMP）共用驱动，V317 实测 TCP 92.9 Mbps / UDP 94.8 Mbps，H417 双核 AMP 长流回显实测 TCP 93.9 Mbps / UDP 94.8 Mbps |
| NetX Duo Addons、NetX Secure、NetX Crypto | [H417 应用服务](examples/dual/README.md#netx-duo-应用服务)、[独立 Crypto](examples/README.md#独立运行-netx-crypto) | HTTP 状态页、DNS、SNTP、MQTT、可选 mDNS、TLS 1.2 服务器，独立 SHA-256、HMAC 和 AES-GCM 示例无需网口 |
| USBX | [docs/usbx.md](docs/usbx.md) | CH32H417 P1 全速（V3F）、[P2 高速](docs/usbx.md#p2-winusb-单向实测)（V3F 或 V5F），均支持 CDC ACM / WinUSB。CH32V317 P4 高速口和 P6 全速口支持双口并发，P4 写 39.1 MB/s、三管读 325.7 Mbps |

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

构建产物为 `$out/single.bin`，烧录见[原厂工具烧录](tools/README.md#用原厂工具烧录)；导出 MRS3 工程执行 `python tools/mrs.py $out`。传 `-DWCH_EXAMPLE=timer|queue` 切换示例，试 M/U + PMP 用 `single-user` 预设，细节见[单核示例](examples/single/README.md)。

### 双核 H417 示例

```powershell
python tools/fetch.py
cmake --preset dual-release
cmake --build --preset dual-release
```

烧录时都从 Flash 0 地址写入：双核 AMP 用 `amp_pair.bin`，V5F 单核用 `v5f_pair.bin`，V3F 单核用 `v3f.bin`。执行 `python tools/mrs.py build/examples/dual-release` 可导出三套 MRS3 工程。传 `-DWCH_EXAMPLE=basic|timer|queue|amp|netx` 切换示例，试 M/U 用 `dual-user`，试以太网用 `dual-netx`，细节见[双核示例](examples/dual/README.md)。

> [!WARNING]
> 单核和双核默认都用内核 SysTick 作为 1 kHz 时基。**进入内核后严禁再调用原厂 SDK 的 SysTick 延时函数（`Delay_Init` / `Delay_Us` / `Delay_Ms`，CH569 含 `mDelayuS` / `mDelaymS`）**，否则会破坏 SysTick 配置导致节拍停振。任务内延时用 `tx_thread_sleep()`；必须保留原厂延时时，通过 `-DWCH_TIM` 或 `-DWCH_V3F_TIM` / `-DWCH_V5F_TIM` 切回硬件定时器。

### 中间件示例

FileX RAM 盘先运行 `python tools/fetch.py --target ch32v317wcu6 --filex`，再编 `single-filex-v317`。用调试器看 `example_count`，详见 [docs/filex.md](docs/filex.md)。

在 V307RC 开发板上使用 Flash 时，运行 `python tools/fetch.py --target ch32v307rct6 --levelx` 同时准备 FileX 和 LevelX。先核对[分区](docs/levelx.md#分区和容量)，再编译 `single-levelx-v307-internal`（片内）或 `single-levelx-v307-spi`（板载 W25Q16）。

NetX Duo 以太网先运行 `python tools/fetch.py --target <料号> --netx`，再编 `single-netx`（V307 10M）、`single-netx-v317`（V317 100M）或 `dual-netx`（H417 100M，生成 `v3f.bin` / `v5f_pair.bin` / `amp_pair.bin`），详见 [docs/netxduo.md](docs/netxduo.md)、[单核直连回显](examples/single/README.md#netx-duo-直连回显)与[双核直连回显](examples/dual/README.md#netx-duo-直连回显)。

用同一个 `--netx` 发布包也能构建 `dual-netx-crypto` 或 `single-netx-crypto-v317`。H417 的 `dual-netx-addons` 还需 `--filex`，`dual-netx-secure` 和 `dual-netx-secure-mdns` 还需 Python 的 `cryptography>=42`。要在同一镜像运行 mDNS、TLS 和 Crypto，选 `dual-netx-secure-mdns`。[直连客户端](examples/dual/README.md#双栈和加密客户端)提供双栈与 DHCPv4（`dual-netx-client`）、HTTPS 与 MQTTS（`dual-netx-tls13`）、DTLS 1.2（`dual-netx-dtls`），后两个预设同样需要 `cryptography>=42`。网络服务预设生成 V5F 单核与 AMP 组合包，首次使用请按[应用服务说明](examples/dual/README.md#netx-duo-应用服务)设置直连主机或测试证书。

[USBX 设备栈](docs/usbx.md)提供 CDC ACM 和 WinUSB 回显。

- CH32H417 先运行 `python tools/fetch.py --target ch32h417qeu6 --usbx`。[P1 全速口](examples/dual/README.md#usbx-全速设备)选 `dual-usbx-fs` 或 `dual-usbx-fs-winusb`，仅运行在 V3F。[P2 高速口](examples/dual/README.md#usbx-高速设备)选 `dual-usbx-hs` 或 `dual-usbx-hs-winusb`，可运行在 V3F 或 V5F。P2 与调试口共用引脚，请按示例分开接线。两种控制器均独占 TIM6。
- [CH32V317](examples/single/README.md#usbx-高速虚拟串口)先运行 `python tools/fetch.py --target ch32v317wcu6 --usbx`，可选 `single-usbx-v317`（P4 CDC）、`single-usbx-v317-winusb`、`single-usbx-v317-fs`（P6 CDC）、`single-usbx-v317-fs-winusb` 和 `single-usbx-v317-dual`（双口并发，插两根线前先确认 VBUS 隔离）。

TraceX 事件追踪直接编 `single-trace`（V307）或 `dual-trace`（H417），或在已有配置加 `-DWCH_TRACE=ON`，导出 `.trx` 方法见 [docs/tracex.md](docs/tracex.md)。

H417 还提供[直连协议示例](examples/dual/README.md#直连协议示例)，包括 DHCPv6 与 IPv6 业务、文件服务、HTTPS、WS/WSS、CoAP/CoAPS、网络管理、邮件、媒体传输和 PPPoE。SSH/SFTP 预设单独使用 wolfSSH 与 wolfCrypt。

## 目录一览

| 目录 | 说明 |
| --- | --- |
| [docs](docs/README.md) | 各组件的移植和使用说明、[M/U 指南](docs/user-mode.md)、[新增目标](docs/add-target.md) |
| [ports](ports/README.md) | ThreadX 青稞内核端口（`i/` 与 `e/`）和 NetX Duo / USBX 控制器驱动 |
| [soc](soc/README.md) | 芯片级节拍驱动、中断向量绑定、芯片配置表和双核 IPC / HSEM |
| [boards](boards/README.md) | 板级启动、时钟核对、串口、以太网与 USB 板级回调和故障现场 |
| [configs](configs/README.md) | `tx_user.h` 内存分档配置、默认定时器、`fx_user.h` 和 `ux_user.h` |
| [examples](examples/README.md) | 单核和双核最小可运行示例 |
| [cmake](cmake/README.md)、[manifests](manifests/README.md) | 164 料号清单、依赖版本与 SHA-256 锁定、构建脚本 |
| [tools](tools/README.md) | 依赖拉取、单核构建准备、MRS3 工程导出与烧录说明 |

## 开源协议

仓库自写代码采用 [Apache-2.0](LICENSE) 协议。`third_party/` 下由脚本拉取的 Eclipse ThreadX、FileX、NetX Duo、USBX 及沁恒原厂 EVT、MRS3 模板沿用各自原有许可。
可选的 [wolfSSH](https://github.com/wolfSSL/wolfssh/releases/tag/v1.6.0-stable) 和 [wolfSSL](https://github.com/wolfSSL/wolfssl/releases/tag/v5.9.6-stable) 上游源码标明 GPL-3.0-or-later，仅 `dual-netx-ssh` 引入。
