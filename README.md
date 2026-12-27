<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief WCH 青稞 RISC-V ThreadX 移植工程简介、支持进度、测试结果、快速上手与开源协议。 -->

# WCH RISC-V 上的 Eclipse ThreadX

面向沁恒（WCH）32 位青稞（QingKe）RISC-V 单片机的 **Eclipse ThreadX**（`v6.5.2.202603b_rel`）移植工程。

- **统一内核端口**：[青稞端口](ports/threadx/qingke/README.md)拆分 32 寄存器（`i/`，RV32I/F）与 16 寄存器（`e/`，RV32E）汇编，支持单核与双核（独立运行 / 双核 AMP），可选硬浮点 FPU、M/U 混合特权级与 PMP 内存保护。
- **全流程工程化**：[目标清单](manifests/targets.json)登记 **164 个料号**，基于 CMake + Ninja 提供依赖拉取与 SHA-256 校验、双核镜像自动合并和 MounRiver Studio 3 工程导出，不修改 `third_party/` 原件。

## 支持进度

当前登记 **164 个可构建目标**（159 个单核 + 5 个双核），全部通过 Debug / Release 构建、镜像校验与离线仿真；其中 **13 块开发板**（1 块双核 + 12 块单核，覆盖 `i/`、`e/` 两套端口与 9 组内核架构）已完成实板验证。计划支持型号见[适配计划](ROADMAP.md)，单核芯片细节见[芯片对照表](docs/single.md)。

| 内核 / 模式 | 端口与 ABI | 涵盖芯片系列 | 目标数 | 构建与仿真 | 真机实板 |
| --- | --- | --- | ---: | --- | --- |
| **V3F + V5F（双核）** | `i/`，`rv32imafc` / 整数可选 | CH32H415 / H416 / H417 | 5 | 5/5 | **已上板**（`CH32H417QEU6`） |
| **V4F** | `i/`，`rv32imac` / `rv32imafc` | CH32V303 / V305 / V307 / V317 | 15 | 15/15 | **已上板**（`CH32V307VCT6`、`CH32V317WCU6`） |
| **V4C** | `i/`，`rv32imac / ilp32` | CH32L103 / M103 / V208 / X033 / X035 / CH591 / CH592 / CH643 | 30 | 30/30 | **已上板**（`CH32X035G8U6`、`CH592F`、`CH32V208WBU6`） |
| **V4A** | `i/`，`rv32imac / ilp32` | CH582 / CH583 | 3 | 3/3 | **已上板**（`CH582M`） |
| **V3F** | `i/`，`rv32imac` / `rv32imafc` | CH32X305 / X315 | 4 | 4/4 | **已上板**（`CH32X315MCU6`） |
| **V3C** | `i/`，`rv32imc / ilp32` | CH570 / CH572 / CH581 / CH584 / CH585 / CH586 / CH587 / CH595 / CH596 | 25 | 25/25 | **已上板**（`CH572D`、`CH585M`） |
| **V3A** | `i/`，`rv32imac / ilp32` | CH32V103 / CH565 / CH569 / CH571 / CH573 | 14 | 14/14 | **已上板**（`CH573F`） |
| **V2A** | `e/`，`rv32ec / ilp32e` | CH32V003 / CH641 | 8 | 8/8 | **已上板**（`CH32V003F4P6`） |
| **V2C** | `e/`，`rv32ec_zmmul / ilp32e` | CH32M007 / V002 / V004 / V005 / V006 / V007 | 26 | 26/26 | 待上板 |
| **V3B** | `i/`，`rv32imc / ilp32` | CH32M030 / V203CCT6 / V205 | 11 | 11/11 | 待上板 |
| **V3V** | `i/`，`rv32imac / ilp32`（标量） | CH32V407 / V467 | 7 | 7/7 | 待上板 |
| **V4B** | `i/`，`rv32imac / ilp32` | CH32V203（除 CCT6） | 12 | 12/12 | **已上板**（`CH32V203G6U6`） |
| **V4J** | `i/`，`rv32imac / ilp32` | CH564 | 4 | 4/4 | 待上板 |
| **合计** | `i/` + `e/` | 22 份 EVT + 2 份 MRS3 模板 | **164** | **164/164** | **9/13 组已上板（13 块板）** |

## 测试结果

### 真机实板（13 块开发板）

下表汇总已归档的历史板测。主回归覆盖烧录回读、多轮独立复位、内核 API 压测、中断抢占与栈水位检查。轮次为各配置的累计次数。新构建的固件仍需单独上板验证。

| 开发板 | 内核 / 端口 | 实测覆盖 | 配置与轮次 | 结果 |
| --- | --- | --- | --- | --- |
| `CH32H417QEU6` | V3F+V5F / `i` | V3F / V5F / 双核 AMP、M/U + PMP + 快速 ECALL | 6 组预设 + 稳定性与故障回归 | **PASS** |
| `CH32V307VCT6` | V4F / `i` | 整数 + FPU、SysTick + TIM6/7/2、M/U + PMP + 快速 ECALL | 10 组、共 24 轮（249,210 拍） | **PASS (100%)** |
| `CH32V317WCU6` | V4F / `i` | 整数 + FPU、TIM2～TIM7 全通道 | 6 组、共 22 轮（519,898 拍） | **PASS (100%)** |
| `CH32V003F4P6` | V2A / `e` | RV32E、2 KiB RAM、TIM2 / TIM1_UP | 5 组、共 20 轮（519,635 拍） | **PASS (100%)** |
| `CH32X035G8U6` | V4C / `i` | 整数、TIM3 / TIM2_UP | 5 组、共 20 轮（517,753 拍） | **PASS (100%)** |
| `CH573F` | V3A / `i` | RAM 跳转向量 + `.highcode`、TMR0～TMR3 | 5 组、共 15 轮（344,744 拍） | **PASS (100%)** |
| `CH592F` | V4C / `i` | RAM 向量、PLL 60 MHz、TMR0～TMR3 | 5 组、共 18 轮（419,763 拍） | **PASS (100%)** |
| `CH582M` | V4A / `i` | RAM 向量、PLL 60 MHz、TMR0～TMR3 | 5 组、共 20 轮（520,058 拍） | **PASS (100%)** |
| `CH572D` | V3C / `i` | `rv32imc`、PLL 100 MHz、TMR0 + `SWI_Handler` | 5 组、共 20 轮（519,315 拍） | **PASS (100%)** |
| `CH585M` | V3C / `i` | `rv32imc`、128 KiB RAM、TMR0～TMR3 | 5 组、共 20 轮（518,846 拍） | **PASS (100%)** |
| `CH32X315MCU6` | V3F / `i` | 整数 + FPU、TIM2 / TIM3 / 32 位 TIM4 | 6 组、共 20 轮（512,582 拍） | **PASS (100%)** |
| `CH32V208WBU6` | V4C / `i` | 整数、TIM2 / TIM3 / TIM4 | 5 组、共 20 轮（523,589 拍） | **PASS (100%)** |
| `CH32V203G6U6` | V4B / `i` | SysTick + TIM2～TIM4、10 KiB RAM、Debug 示例 | 6 组、共 20 轮（520,160 拍） | **PASS (100%)** |

12 块单核开发板的主回归合计 **68 组、239 轮、5,685,553 拍**。`CH32V307VCT6` 另有 **5 组、8 轮** M/U 故障与双栈专项，覆盖 PMP 开启和关闭。计入专项后合计 **73 组、247 轮**，上表和拍数只统计主回归。

历史离线回归覆盖 **164 个目标**的构建校验与反汇编 ISA 检查，另有 **4,428 次** Eclipse ThreadX 官方用例仿真通过。

## 先跑起来

使用 Windows x64、CMake 3.26+（Ninja）、Python 3.10+ 和 MounRiver Studio 3 自带的 WCH GCC 12。自定义工具路径见[工具说明](tools/README.md)。以下命令均在仓库根目录的 PowerShell 中执行。

```powershell
python -m pip install -r tools/requirements.txt
python tools/fetch.py --list-targets
```

### 单核示例

将 `$chip` 替换为对应的小写完整料号（如 `ch32v307vct6`、`ch32v003f4p6`、`ch592f`）：

```powershell
$chip = "ch32v307vct6"
$out = "build/examples/$chip-release"
python tools/fetch.py --target $chip
cmake --preset single-release -B $out -DWCH_TARGET=$chip
cmake --build $out
```

构建成功后，用[原厂工具烧录](tools/README.md#用原厂工具烧录)构建目录下的 `single.bin`。需要 MRS3 工程时运行 `python tools/mrs.py $out`。

默认构建最简的 `basic` 示例，可传 `-DWCH_EXAMPLE=timer` 或 `queue` 切换示例；单核默认关闭 M/U 与 PMP，支持 U 态的型号可改用 `single-user` 预设（无硬件 PMP 的 V4B/V3B 追加 `-DWCH_PMP=OFF`），详见[单核示例](examples/single/README.md)、[单核说明](docs/single.md)与 [M/U 与 PMP 指南](docs/user-mode.md)。

### 用 NetX Duo 测试 V307 和 V317 以太网

CH32V307VCT6 的 `single-netx` 使用片内 10M PHY，CH32V317WCU6 的 `single-netx-v317` 使用片内 10/100M PHY。两块板都已直连电脑验证 IPv4、ARP、Ping 和 UDP/TCP 回显，V317 实测协商到 100 Mbps 全双工。按板型运行 `python tools/fetch.py --target <料号> --netx` 准备依赖。接线、构建、烧录和访问地址见[直连回显示例](examples/single/README.md#netx-duo-直连回显)。其他示例无需下载 NetX Duo。

### 双核示例

```powershell
python tools/fetch.py
cmake --preset dual-release
cmake --build --preset dual-release
```

- 默认构建自动生成两份组合镜像。用[原厂工具烧录](tools/README.md#用原厂工具烧录)时，双核 AMP 选 `amp_pair.bin`，V5F 单核选 `v5f_pair.bin`，V3F 单核选 `v3f.bin`。
- 运行 `python tools/mrs.py build/examples/dual-release` 可导出三套工程。配置时可传 `-DWCH_EXAMPLE=basic|timer|queue|amp` 切换示例，或改用 `dual-user` 预设体验 M/U 混合特权级与 PMP。
- 串口观察、其他封装配置、常用 CMake 开关与移植原理详见[双核示例](examples/dual/README.md)、[双核板级说明](boards/dual/README.md)、[移植说明](docs/porting.md)和 [M/U 指南](docs/user-mode.md)。

> [!WARNING]
> 单核与双核默认均使用内核 **SysTick** 作为 RTOS 时基（释放全部硬件 TIM/TMR）。**使用 SysTick 时，内核启动后禁止调用原厂 SDK 的 SysTick 延时函数（`Delay_Init` / `Delay_Us` / `Delay_Ms`，CH569 含 `mDelayuS` / `mDelaymS`）**，否则会破坏 SysTick 配置导致系统节拍停振或异常；任务延时请使用 `tx_thread_sleep()`。如需释放 SysTick 给原厂延时或外设，可通过 `-DWCH_TIM=<编号>`（单核）或 `-DWCH_V3F_TIM` / `-DWCH_V5F_TIM`（双核）切回硬件定时器。

### 用 USBX 测试 V317 高速 USB

CH32V317WCU6 评估板的 **P4 高速口**和 **P6 全速口**均已在 Windows 上分别验证 CDC ACM 虚拟串口和 WinUSB 批量回显。P4 默认用 `single-usbx-v317`，P6 默认用 `single-usbx-v317-fs`，预设名加 `-winusb` 即可切换为 WinUSB。首次构建先运行 `python tools/fetch.py --target ch32v317wcu6 --usbx`。

`single-usbx-v317-dual` 可同时运行 P4 WinUSB 和 P6 CDC ACM。**两口 VBUS 共网，接两根线前先确认供电隔离。** 详见[评估板接线](boards/single/ch32v317/README.md#双口供电)和[构建与回显](examples/single/README.md#usbx-高速虚拟串口)。

### 用 TraceX 查看调度和中断

用 `single-trace`（CH32V307VCT6）或 `dual-trace`（CH32H417QEU6）预设运行队列示例，也可以在自己的配置中加 `-DWCH_TRACE=ON`。暂停目标核，把 `wch_trace_buffer` 导出为 `.trx`。详见[构建、抓取与时间戳说明](docs/tracex.md)。普通预设默认关闭追踪。

## 目录与文档

| 目录 | 说明 |
| --- | --- |
| [ports](ports/README.md) | ThreadX 青稞内核端口（`i/` 与 `e/`）和按控制器 IP 组织的 [NetX Duo](ports/netxduo/README.md)、[USBX](ports/usbx/README.md) 端口 |
| [soc](soc/README.md) | 芯片级节拍驱动、中断向量绑定、芯片清单与双核 IPC/HSEM |
| [boards](boards/README.md) | 板级启动、时钟核对、串口、有界 `_sbrk` 与故障现场 |
| [configs](configs/README.md) | ThreadX 内核裁剪、默认节拍定时器和 USBX 设备栈配置 |
| [examples](examples/README.md) | 单核与双核最小可运行示例 |
| [cmake](cmake/README.md)、[manifests](manifests/README.md) | 目标清单、版本与 SHA-256 锁定、构建脚本 |
| [tools](tools/README.md) | 依赖拉取、单核构建准备、MRS3 工程导出 |
| [docs](docs/README.md) | 移植教程、单核芯片表、M/U 与 PMP 指南、[新增目标](docs/add-target.md)、[适配计划](ROADMAP.md) |

## 开源协议

仓库自研代码采用 [Apache-2.0](LICENSE) 协议，文件头标注 SPDX 信息。`third_party/` 中由脚本拉取的 Eclipse ThreadX、NetX Duo、USBX、沁恒原厂 EVT 与 MRS3 模板沿用各自原始许可协议。
