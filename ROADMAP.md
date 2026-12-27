<!-- SPDX-License-Identifier: Apache-2.0
     @file ROADMAP.md
     @brief 后续适配芯片顺序、内核验收标准和组件移植计划。 -->

# 芯片和组件适配计划

[实板记录](README.md#测试结果)已覆盖 CH32H417QEU6 和 **12 块单核青稞开发板**，包括 `qingke/i/` 与 `qingke/e/` 两套端口、8 种单核青稞内核及双核 H4。其余登记目标已通过 Debug、Release 构建、镜像检查和离线仿真。接下来补齐剩余代表内核的实板验证，内核验收完成后再接入中间件。

## 第一阶段：补齐各系列内核

按[芯片和原厂包对照表](docs/single.md)选目标。工程共用[青稞端口](ports/threadx/qingke/README.md)，按 ABI 选择 `i/` 或 `e/` 的上下文实现。启动、内存、IRQ 和定时器按料号配置。新板按[接入步骤](docs/add-target.md)登记。修改公共代码后，用 H417 基线检查已有固件。

### 下一轮上板顺序

1. **已上板完成**：V4F（`CH32V307VCT6`、`CH32V317WCU6` 整数与硬浮点）、V4C（`CH32X035G8U6`、`CH592F`、`CH32V208WBU6`）、V4B（`CH32V203G6U6`，10 KiB RAM、SysTick 与 TIM2～TIM4）、V4A（`CH582M`）、V3F（`CH32X315MCU6` 整数、硬浮点与 32 位 TIM4）、V3C（`CH572D`、`CH585M`）、V3A（`CH573F`，已修复 `PFIC->CFGR` 关闭硬件压栈与嵌套）、V2A（`CH32V003F4P6`，16 寄存器与 2 KiB RAM）。
2. **待补代表内核**：`V2C`（如 CH32V006，`rv32ec_zmmul`）、`V3B`（CH32M030 / CH32V205）、`V3V`（CH32V407 / V467 标量模式）、`V4J`（CH564 原厂库）以及 `CH571K` 的 SysTick 节拍。
3. **专项补测**：为已上板单核补充断电冷启动、真实硬件外设中断与外部时基校准；检查带无线功能芯片的空闲 `wfi` 与调试口行为。
4. **H4 其余封装**：H415、H416 和新增 H417 封装核对 25 MHz 时钟、启动分区和引脚。V3F 单核、V5F 单核和双核 AMP 分别启动并检查每个核的计数和故障记录。

### 还缺哪些原厂资料

CH564、CH581M 的启动文件目前来自 MRS3 自带的原厂模板。继续跟踪官网 EVT，换包前重核时钟、向量和内存。CH32X034、[CH645](https://www.wch.cn/products/CH645.html) 暂未取得能核对的公开启动文件、链接脚本和芯片头文件，未计入已接入数。CH32V307FBP 和 CH32V406RET 仅在部分原厂芯片识别说明中找到，还需要完整料号和分区依据。和[全系列资料清单](https://chatgpt.com/space/page_dea32a00c6e081919bc049f50f8e3c58)对照时，以[本地登记表](manifests/targets.json)为当前可构建范围。

## 第一阶段验收标准

- 编译检查：纳入支持的型号均需通过 Debug 和 Release 编译、链接，并通过仓库外的 ELF 和 BIN 校验。每种内核移植方案至少在一部代表开发板上实测；暂时只有编译通过而未上板的型号，在文档里如实标注。
- 实板回归：上板覆盖复位、节拍、抢占、时间片、睡眠、队列、信号量、互斥锁、事件组、内存池、软件定时器、外设中断和栈水位。以 H417 为例，V3F、V5F、AMP 各连续运行约 10 分钟并加做多次冷启动复位，出现死锁、异常复位或结果偏差必须修复后重测。
- 小资源芯片优先调整线程数量、定时器执行方式和栈大小，保留栈检查与 API 错误检查。记录链接报告、线程数、栈水位和容量缺口。确实放不下的配置单列说明，缺板、工具链缺陷或未定位故障分开记录。
- H417 遗留收尾项：用外部时基（逻辑分析仪或示波器）校准 H417 实测耗时；在 MounRiver Studio 3 图形界面中完整走通导出工程的编译、烧录和单步调试。

## 第二阶段：接入 ThreadX 中间件组件

[TraceX 事件追踪](docs/tracex.md)已接入青稞端口，单核和双核队列示例已做离线验证。待实板核对中断号、时间戳和记录开销，并用 TraceX 打开实板抓取的文件。

[NetX Duo 直连回显](examples/single/README.md#netx-duo-直连回显)已在 CH32V307VCT6 片内 10M PHY 和 CH32V317WCU6 片内 10/100M PHY 上验证 IPv4、ARP、ICMP、UDP 和 TCP。V317 实测百兆全双工。两者共用 [ETH MAC 端口](ports/netxduo/eth/README.md)，DMA 直接收发连续包，只有发送多段包链时才合并载荷。

[USBX 设备示例](examples/single/README.md#usbx-高速虚拟串口)已在 CH32V317WCU6 上完成以下实板验证。

- 单口分别使用 [P4 高速控制器](ports/usbx/usbhs/README.md)和 [P6 全速控制器](ports/usbx/usbfs/README.md)，两口均通过 Windows 枚举、CDC ACM 和 WinUSB 回显。P4 还验证了单向收发、强制全速下的 64 B 端点，以及空闲和传输中复位协议引擎后的重新枚举与收发。
- 双口使用 P4 WinUSB 和 P6 CDC ACM，已同时枚举并完成并发随机回显。诊断镜像对每个端口各模拟 3 次协议引擎持续忙，触发单口复位和重新枚举，另一口始终保持原句柄并继续回显。当前[双口预设](cmake/single/README.md#usbx-设备)暂不支持 MRS3 导出和 TraceX。

后续各组件配独立示例和回归用例。

1. FileX + LevelX：先在 RAM 盘上跑通 FileX，再挂 LevelX 对接片上或外部 Flash，重点测擦写均衡和异常掉电恢复。
2. NetX Duo 继续验证 V307 的连续短段收发，补充回环、网线插拔与长时间收发测试，按板型扩展其他 PHY。
3. USBX 继续验证 P4 经全速集线器自动降速、两口的挂起恢复和物理插拔，后续接入 MSC、HID 和 Host 模式。
4. GUIX 及无线协议栈共存：按具体板子的屏幕、RAM 和射频条件分别验证，不在小 RAM 芯片上强行集成图形库。
