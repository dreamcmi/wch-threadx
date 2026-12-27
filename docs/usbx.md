<!-- SPDX-License-Identifier: Apache-2.0
     @file usbx.md
     @brief USBX 设备栈在 WCH CH32V317 上的适配情况、实测效果与移植方法。 -->

# USBX 设备协议栈

## 适配情况

当前适配 Eclipse ThreadX USBX `v6.5.2.202603_rel` 的设备栈（Device），直接复用官方 `ports/generic/inc` 通用端口，底层临界区和同步对象走 ThreadX。实板目标为 CH32V317WCU6 纯 M 态，外部 8 MHz 晶振倍频到 144 MHz；高速 PHY PLL 从 HSE 二分频拿 4 MHz 参考时钟，全速口也从这个 PLL 取 48 MHz。

板子上两个 USB 口各有一套独立的设备控制器驱动（DCD）：

- P4 高速口（USBHS，PB6 / PB7）对应 [ports/usbx/usbhs/ux_dcd_wch.c](../ports/usbx/usbhs/ux_dcd_wch.c)。非零数据端点使用硬件双缓冲 DMA 预装和自动翻转 DATA0/1，一个端点号只配一个方向。纯整数 M 态且关闭 TraceX 时，默认开启快速整包续传入口（`WCH_USBHS_FAST_IRQ`），连续整包直接在关中断里换 DMA 地址续传，不走完整的 ThreadX 现场保存和调度，碰到尾包、短包、控制请求或复位再转回完整入口唤醒线程。数据端点上限可通过 `UX_MAX_DEVICE_ENDPOINTS` 调整（默认 3，硬件上限 15），可扩成多条批量 IN 管道并行上行。
- P6 全速口（USBFS，PA11 / PA12）对应 [ports/usbx/usbfs/ux_dcd_wch_usbfs.c](../ports/usbx/usbfs/ux_dcd_wch_usbfs.c)。驱动走单缓冲模式，逐包把应用缓冲区设成 DMA 基址并由软件翻转 DATA 位，目前支持 EP1～EP3。

两套驱动都在优先级 3 的内部控制线程里处理 EP0，补齐了 USBX v6.5.2 的重复 `SetConfiguration`、`SetInterface` 和端点状态校验等标准请求。遇到协议引擎（SIE）异常持续忙时，驱动会强停 DMA、等 600 ms 后复位重枚举；如果连 DMA 都确认停不下来，会直接调用 `wch_panic` 停机保护内存。

设备类支持官方 CDC ACM 虚拟串口和自定义 WinUSB 批量设备两种。CDC ACM 开启了 `UX_DEVICE_ENDPOINT_BUFFER_OWNER=1` 和 `UX_DEVICE_CLASS_CDC_ACM_ZERO_COPY`，批量数据直接 DMA 进出应用缓冲。WinUSB 带 Microsoft OS 1.0 描述符，Windows 插上自动绑定系统 WinUSB 驱动，不分配 COM 口。单口可以在 P4 或 P6 上任选其中一种；双口预设（`single-usbx-v317-dual`）在同一个 ThreadX 内核上同时跑 P4 WinUSB 和 P6 CDC ACM，构建时把全速侧的 USBX 库、驱动和应用单独编成静态库，再用 `objcopy` 重命名里面的 137 个 USBX 符号实现隔离。

目前只做 Device 模式的控制、批量和中断传输，未实现等时传输、远程唤醒、同端点号双向复用以及 USB Host。双口模式只能用 CMake 构建，不支持 MRS3 导出和 TraceX。

## 适配效果

以下均为 CH32V317WCU6（144 MHz、32 KiB RAM、WCH GCC 12.2.0、Release `-O3`、`rv32imac/ilp32`、纯 M 态）直连 Windows x64 主机的实板结果。方向以电脑为准，速率取十进制 MB/s（乘 8 为 Mbps）中位数，回显按完成往返的一份有效载荷计，全程逐字节核对：

| 模式 | 电脑写（OUT） | 电脑读（IN） | 双向回显 | 条件与备注 |
| --- | ---: | ---: | ---: | --- |
| P4 USBHS 单口 WinUSB | 35.1～**39.1 MB/s** | **30.9 MB/s**（单管） | 14.9～**15.6 MB/s** | 64 KiB×8 写 35.1 MB/s；主机匹配 10 KiB×16 轮询写 39.1 MB/s |
| P4 USBHS 三管 IN 并行（WinUSB + `RAW_IO`） | — | **40.6 MB/s（325.0～325.7 Mbps）** | — | 4 KiB 块连续 64 轮（3 GiB）零错零超时，中位数 325.02 Mbps；1 KiB 块 12 轮中位数 325.45 Mbps |
| P4 USBHS 单口 CDC ACM | **33.9 MB/s** | **25.4～25.6 MB/s** | 14.3～**14.9 MB/s** | Windows 自带 `usbser` |
| P6 USBFS 单口（CDC / WinUSB） | **1.11～1.14 MB/s** | **1.14～1.15 MB/s** | **0.55 MB/s** | 接近全速批量带宽上限 |
| 双口并发（P4 WinUSB + P6 CDC ACM） | P4 35.1 / P6 0.99 MB/s | P4 28.9 / P6 1.14 MB/s | **P4 14.44 / P6 0.556 MB/s** | 三组共 192 轮（4.62 GB 随机数）零错零掉线；回显中位数取自其中 128 轮大块长测 |

Windows Hub 描述符核验、WinUSB 74 项 EP0 控制请求、短包/整包/ZLP、P4 强制全速模式（64 B 端点）以及 5 次软件复位重连均已通过。故障隔离方面，诊断固件分别对 P4 和 P6 各模拟 3 次 SIE 持续忙，出事端口都会停 DMA、等 600 ms 后重新枚举，另一口始终保持原句柄并继续正常回显（6 次测试期间对端累计验证约 60.4 MB 零出错）。

32 KiB SRAM 下高速缓冲占得很满：单口优化 WinUSB 用 2×10 KiB 缓冲后链接余量约 240 B；双口 Release 用 P4 2×6 KiB + P6 2×768 B 后链接余量约 480 B。增加业务线程或对象前要先缩小收发块重新核算。

物理手动拔插 USB 线、USB 挂起与唤醒、P4 经过外部全速集线器自动降速，以及在 MRS3 IDE 中编译调试尚未实测。

## 如何移植代码到自己的项目中

### 1. 先在本仓库跑通预设

```powershell
python tools/fetch.py --target ch32v317wcu6 --usbx
$preset = 'single-usbx-v317'   # 可选值见下表
cmake --preset $preset
cmake --build --preset $preset
```

| 预设名 | P4 高速口 | P6 全速口 | 导出 MRS3 |
| --- | --- | --- | --- |
| `single-usbx-v317` | CDC ACM | 关 | 支持 |
| `single-usbx-v317-winusb` | WinUSB | 关 | 支持 |
| `single-usbx-v317-fs` | 关 | CDC ACM | 支持 |
| `single-usbx-v317-fs-winusb` | 关 | WinUSB | 支持 |
| `single-usbx-v317-dual` | WinUSB | CDC ACM | 不支持（仅 CMake） |

> **双口供电注意**：CH32V317 官方评估板原理图上 P4 和 P6 的 VBUS 直接连在同一条 5 V 电源网上，开关 S3 隔不开两口。同时插两根 USB 线前先确认两路上游电源有隔离，避免反向供电。

单口需要 MRS3 工程时运行 `python tools/mrs.py build/examples/$preset --target ch32v317wcu6`。烧录 `single.bin` 后，CDC ACM 直接在电脑串口工具里发数据看回显；WinUSB 会自动绑定驱动并暴露接口 GUID `{F7ADB823-FFAC-4625-A5EA-28D0368F363A}`，主机在接口 0 用 `WinUsb_WritePipe`（`0x01`）写入、`WinUsb_ReadPipe`（`0x82`）读回。

### 2. 手动移植单口到你自己的工程

前提是工程里已经跑通 [ThreadX](threadx.md)，外部 8 MHz 晶振，系统时钟配到 144 MHz，且工程包含原厂 `ch32v30x_rcc.c`。

#### 第一步：准备文件

- USBX 官方源码（`v6.5.2.202603_rel`）：头文件加 `common/core/inc` 和 `ports/generic/inc`（用 CDC ACM 再加 `common/usbx_device_classes/inc`）；源文件只编设备栈需要的 `common/core/src/` 下 `ux_system_*.c`、`ux_utility_*.c`、`ux_trace_*.c`、`ux_device_stack_*.c`（用 CDC ACM 再加 `common/usbx_device_classes/src/ux_device_class_cdc_acm_*.c`）。
- 本仓库驱动和配置：拷 `configs/single/ux_user.h` 到头文件路径，按需修改接口数、端点数和 EP0 长度。走 P4 高速口拷 `ports/usbx/usbhs/ux_dcd_wch.[ch]`、`boards/single/ch32v317/usbhs.c`、`boards/single/ch32v317/usb_phy.h`；走 P6 全速口拷 `ports/usbx/usbfs/ux_dcd_wch_usbfs.[ch]`、`boards/single/ch32v317/usbfs.c`、`boards/single/ch32v317/usb_phy.h`。
- `usbhs.c`、`usbfs.c` 和 `ux_dcd_wch_usbfs.c` 顶部有 `#ifdef WCH_USBX` / `WCH_USBX_FS` 保护，移植时记得在工程宏里加上（或直接去掉保护），否则链接会报找不到函数。驱动停机路径调用了 `wch_fault.h` 的 `wch_panic()`，沿用 ThreadX 端口的实现即可。

#### 第二步：加编译宏与绑定中断

全局定义 `UX_INCLUDE_USER_DEFINE_FILE` 和 `WCH_USBX`。走全速口加 `WCH_USBX_FS`；复用示例 WinUSB 类加 `WCH_USBX_WINUSB`。

在大写 `.S` 汇编文件里绑定中断。初次移植先用统一入口：

```asm
#include "wch_irq.h"
    WCH_THREADX_IRQ USBHS_IRQHandler, wch_usbhs_isr   /* 高速口 */
    /* WCH_THREADX_IRQ USBFS_IRQHandler, wch_usbfs_isr   全速口 */
```

枚举和收发稳定后，如果满足“纯整数 M 态且关闭 TraceX”，需要更高高速吞吐时再对照 [soc/single/vectors.S](../soc/single/vectors.S) 移入 `WCH_USBHS_FAST_IRQ` 快速续传汇编并定义该宏。

#### 第三步：在线程里按顺序启动

不能在 `tx_application_define()` 里直接调 `wch_usbhs_start()` 或 `wch_usbfs_start()`，因为启动函数复位控制器时会调用 `tx_thread_sleep()`，调度器还没跑起来会失败。把下面这段放进初始化线程（完整代码见 [examples/single/usbx.c](../examples/single/usbx.c)）：

```c
ux_system_initialize(ux_memory_pool, sizeof(ux_memory_pool), UX_NULL, 0);
ux_device_stack_initialize(high_speed_desc, sizeof(high_speed_desc),
                           full_speed_desc, sizeof(full_speed_desc),
                           strings, sizeof(strings) - 1,
                           languages, sizeof(languages), UX_NULL);
/* 注册 CDC ACM 类，或注册自定义 WinUSB 类 + Microsoft 扩展 */
ux_device_stack_class_register(...);
wch_usbhs_start();   /* 全速口调 wch_usbfs_start() */
```

#### 第四步：移植注意事项

USBHS 和 USBFS 都直接拿应用提供的缓冲区做 DMA。缓冲区必须位于 DMA 可访问的 SRAM 且 4 字节对齐，在请求完成或取消前不能改内容或复用。OUT 接收长度必须是最大包长（高速 512 B、全速 64 B）的非零整数倍；IN 允许发短尾包。

DCD 内部控制线程优先级是 3。收发业务线程（如优先级 5）在 `tx_thread_create()` 时建议把抢占阈值设为 3，防止线程刚拿到端点句柄还没提交请求，控制线程突然抢占并拆除接口。线程进入阻塞等待后控制线程仍可正常运行。

需要开多条高速 IN 管道时，在全局宏或 `ux_user.h` 把 `UX_MAX_DEVICE_ENDPOINTS` 调大（例如 1 条 OUT `0x01` 加 3 条 IN `0x82`/`0x83`/`0x84` 设为 4，上限 15），同步更新高/全速描述符，并重算内存池和 DMA 缓冲。主机端可在各 IN 管道开启 WinUSB `RAW_IO`，每管预排两个 256 KiB 异步读。多路 IN 设置超时要留足调度余量（例如 8 tick），不要直接照搬 OUT 的 2 tick。

如果要在单颗芯片上同时使用 P4 和 P6，因为 Eclipse USBX 设备栈用全局指针 `_ux_system_slave` 管状态，不能在一个固件里直接初始化两次。可以参考 [cmake/single/usbx.cmake](../cmake/single/usbx.cmake) 和 [usbx-isolate.cmake](../cmake/single/usbx-isolate.cmake)，把全速侧的 USBX 源码、`ux_dcd_wch_usbfs.c` 和全速业务代码单独编成一个静态库，用 `riscv-wch-elf-objcopy --redefine-syms` 给库里的 USBX 符号统一加前缀，再链接到主工程。

示例沿用了 EVT 的演示 VID/PID（`1A86:FE0C`），产品固件必须换成合法授权的 VID/PID 和唯一序列号。另外，程序运行中重新连接 WCH-LinkE 的 OpenOCD 会话后，HSE 和 USBHS PHY PLL 的使能位可能已被清零，此时直接 `resume` 会导致两个口都通信失败，需要复位重跑并等主机重新枚举。
