<!-- SPDX-License-Identifier: Apache-2.0
     @file ROADMAP.md
     @brief 后续适配芯片顺序、内核验收标准和组件移植计划。 -->

# 芯片和组件适配计划

目前已上板 13 块青稞开发板（双核 CH32H417QEU6 + 12 块单核），已登记的 164 个目标全部跑通 Debug / Release 构建、镜像校验和离线仿真。现有组件的适配细节和验证结果维护在 [ThreadX](docs/threadx.md)、[TraceX](docs/tracex.md)、[FileX](docs/filex.md)、[NetX Duo](docs/netxduo.md) 和 [USBX](docs/usbx.md)，本页只列待补项和下一步计划。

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

- [TraceX](docs/tracex.md)：补纯内核队列示例的实板中断号、时间戳精度和记录开销测试，并在 PC 端 TraceX GUI 直接打开实板导出的 `.trx` 文件。
- [FileX](docs/filex.md) 的 RAM 盘已在 V317 上验证读写和重挂载。V203 的 4 KiB 盘还需实板验证。
- [NetX Duo](docs/netxduo.md) 在 V307、V317 与双核 H417（V3F/V5F/AMP）已通过直连回显验证。待补 V307 连续短段压测、交换机多机、物理拔插网线和长时间老化，按板型扩展外置 PHY。
- [Addons、Secure 与 Crypto](examples/dual/README.md#netx-duo-应用服务) 已在 H417 上验证 HTTP、DNS、mDNS、SNTP、MQTT、TLS 1.2 服务器和独立 Crypto。[TLS 客户端](docs/netxduo.md#在-h417-上主动连接-tls-服务)已用短时台架程序完成 AMP 互通，仍需接入可信时钟。其余 Addons 仍需按协议补板级互操作，尤其是 PPPoE、PTP 与双接口 NAT。V317 的独立 Crypto 待上板。IPv6、DHCPv6、Azure IoT 和硬件算法加速另行验证。
- [USBX](docs/usbx.md) 已在 H417 P1 验证 V3F 全速回显，P2 高速专项固件已分别在 V3F、V5F 完成 [WinUSB 单向实测](docs/usbx.md#p2-winusb-单向实测)。后续复测 P2 独立回显镜像，补 P1 双头 Type-C 连接、V317 P4 经全速集线器自动降速、挂起恢复和物理拔插测试，再扩展 MSC、HID 和 Host 模式。

计划新接入的组件（每个配独立示例和回归）：

1. 接入 LevelX，通过 FileX 读写片上或外部 Flash，验证擦写均衡和异常掉电恢复。
2. GUIX 与无线协议栈共存：按具体板子的屏幕、RAM 和射频条件单独验证，不在小 RAM 芯片上硬塞图形库。
