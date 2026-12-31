<!-- SPDX-License-Identifier: Apache-2.0
     @file ROADMAP.md
     @brief 后续适配芯片顺序、内核验收标准和组件移植计划。 -->

# 芯片和组件适配计划

ThreadX 内核主回归已覆盖 13 块青稞开发板（双核 CH32H417QEU6 和 12 块单核），已登记的 164 个目标全部跑通 Debug / Release 构建、镜像校验和离线仿真。各组件的移植方法和验证结果见[文档索引](docs/README.md)，本页列出待补项和下一步计划。

## 第一阶段：补齐剩余内核与收尾

按 [ThreadX 芯片对照表](docs/threadx.md#适配情况)选目标，新板按[接入步骤](docs/add-target.md)登记。改公共代码后用 H417 基线核对现有固件。

### 接下来要补测的板子

1. 补齐剩余代表内核上板：`V2C`（如 CH32V006，`rv32ec_zmmul`）、`V3B`（CH32M030 / CH32V205）、`V3V`（CH32V407 / V467 标量模式）、`V4J`（CH564）以及 `CH571K` 的 SysTick 节拍。
2. 为已上板单核补断电冷启动、真实硬件外设中断和外部时基校准，并检查无线系列空闲 `wfi` 与调试口行为。
3. H4 其余封装（H415、H416 及其他 H417 封装）核对 25 MHz 晶振、启动分区和引脚；用逻辑分析仪或示波器校准 H417 实测耗时；在 MounRiver Studio 3 图形界面中完整走通导出工程的编译、烧录和单步调试。

### 缺少的原厂资料

CH564、CH581M 目前使用 MRS3 自带的 NoneOS 模板，官网放出 EVT 后再核对切换。CH32X034、[CH645](https://www.wch.cn/products/CH645.html) 暂缺公开启动文件、链接脚本和头文件，未计入清单。CH32V307FBP 和 CH32V406RET 缺完整料号和分区依据。当前可构建范围以 [targets.json](manifests/targets.json) 为准。

### 第一阶段验收标准

- 所有登记型号须通过 Debug / Release 编译、链接及仓库外的 ELF / BIN 校验；每种内核移植方案至少上板实测一块代表板，尚未上板的在文档中如实标注。
- 实板回归覆盖复位、节拍、抢占、时间片、睡眠、队列、信号量、互斥锁、事件组、内存池、软件定时器、外设中断和栈水位。以 H417 为例，V3F、V5F、AMP 各连续跑约 10 分钟并加做多次冷启动复位，出现死锁、异常复位或偏差必须修复后重测。
- 小内存型号优先裁线程数、将定时器放入 ISR 并收紧栈大小，但保留栈检查和 API 错误检查，如实记录栈水位和容量缺口。

## 第二阶段：完善现有组件并扩展新组件

已适配组件的待补项：

- [TraceX](docs/tracex.md) 的 10 个示例已在 H417 通过短测。后续补实板中断号、时间戳精度和记录开销测试，并在 PC 端 TraceX GUI 直接打开实板导出的 `.trx` 文件。
- [FileX](docs/filex.md) 的 24 个示例和 [LevelX](docs/levelx.md#v307rc-实测) 的 12 个示例已在 CH32V307RCT6 上用重定位镜像通过 40 个配置的短测，其中 34 个使用 RAM 介质，6 个使用真实 NOR。V317 已验证 RAM 盘读写和重挂载，V203 的旧版 4 KiB 盘仅有仿真记录。
- [LevelX](docs/levelx.md) 已在 CH32V307RCT6 开发板的片内和外部 NOR 上验证复位后读回及块回收。后续补真实 NAND、写入中途断电恢复、长期擦写分布和其他存储布局。
- [NetX Duo](docs/netxduo.md) 在 V307、V317 与双核 H417（V3F/V5F/AMP）已通过直连回显验证。待补 V307 连续短段压测、交换机多机、物理拔插网线和长时间老化，按板型扩展外置 PHY。
- [Addons、Secure 与 Crypto](examples/NetX/README.md) 已整理为按协议拆分的 38 个独立 NetX Duo 示例（覆盖 IP/ARP/ICMP/TCP/UDP/DHCP/DNS/mDNS/MQTT/HTTP/HTTPS/TLS/SNTP/FTP/TFTP/IPv6/Crypto/性能基准）。历史直连验证已在 H417 AMP 与 NUCLEO-H563ZI 覆盖主要协议栈；加密客户端仍需接入可信时钟。
- [USBX](docs/usbx.md) 原有 14 个设备及复合设备示例中，13 个在 H417 通过主机短测。使用 [P2 吞吐测试](examples/USBX/Performance/ThroughputBench/README.md)继续排查 Windows CDC 单向读取与 WinUSB 的差距。[PowerAndDescriptors](examples/USBX/Device/PowerAndDescriptors/README.md) 仅验证了描述符、CDC 查询和拔插事件，未观察到主机授权远程唤醒或空闲挂起。后续补设备主动远程唤醒、USB Host HCD 与 OTG 驱动。V317 P4/P6 的历史回显结果见 [V317 实测](docs/usbx.md#v317-实测)。
- [等时传输](ports/usbx/README.md#等时传输)已接入全速逐包 DMA、高速乒乓 DMA、高速突发 DMA、CH565W 和 CH569W 的 USBHS，以及 V203 和 V208 的独立 USBD。H417 P1 全速和 P2 高速的 [IsoLoopback](examples/USBX/Device/IsoLoopback/README.md)、Audio、Video 均已上板。P2 音视频已通过反复开流和连续取流，Windows 采集方式的影响见[实板记录](docs/usbx.md#实板记录)。下一步按 IP 补测其他控制器的短包、空包、丢包、Alt 切换、总线复位和高速回落全速。
- [高速 CDC ACM 回显](examples/USBX/Device/CdcAcmEcho/README.md)已完成 H417 P2 突发接收响应模式、连续回显和 V317 P4 整包空闲检测的构建与离线验证。后续在两块板上核对 512 B 往返延迟、连续传输和断线重连。
- [X315 P1 高速 CDC ACM](docs/usbx.md#x315-p1-高速-cdc-acm) 已在 SRAM 中通过实板回显。后续验证 Flash 冷启动，排查空闲时执行 `WFI` 后 EP0 收不到有效 SETUP 数据的原因。
- [CH592F 全速 CDC ACM](docs/usbx.md#ch592f-全速-cdc-acm) 已从应用 Flash 启动，实板通过枚举、单向收发、整包往返和大块回显测试。断电冷启动、拔插重连和长时间稳定性待验证。
- [CH585M 全速和高速 CDC ACM](docs/usbx.md#ch585m-全速和高速-cdc-acm) 两种镜像已分别从 SRAM 启动，通过了枚举、整包往返和大块数据回显测试。后续验证 Flash 冷启动、断线重连和长时间稳定性。

后续按板子的屏幕、RAM 和射频条件验证 GUIX 与无线协议栈共存，分别提供独立示例和回归。
