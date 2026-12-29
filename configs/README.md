<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX、FileX、LevelX 和 USBX 的编译期配置与 H4 时基选择。 -->

# 组件配置

每个组件共用一份配置头。CMake 把本目录加入头文件搜索路径，在 H415、H416、H417 上定义 `WCH_SOC_CH32H4`，其余型号按清单定义 `WCH_RAM_KB`。手工移植时，这两个宏只能定义一个。内核、组件库、汇编和应用要使用同一套配置。

已有工程请重新运行 CMake 配置和构建命令。手工维护的工程把头文件搜索路径改为 `configs/`。使用 MRS3 时还要[重新导出工程](../tools/README.md)。

## ThreadX 节拍和栈

`TX_INCLUDE_USER_DEFINE_FILE` 引入 [tx_user.h](tx_user.h)。所有目标都用 1 kHz 节拍并启用 `TX_ENABLE_STACK_CHECKING`。H4 的 V3F 和 V5F 各有独立的内核对象，定时器线程栈为 2 KiB。其余芯片按 RAM 容量分配栈空间。

| RAM 容量 | 中断栈 | 空闲栈 | `TX_MINIMUM_STACK` | 纯 M 态软件定时器回调 |
| --- | ---: | ---: | ---: | --- |
| 2 KiB | 384 B | 96 B | 384 B | 节拍 ISR |
| 4～8 KiB | 640 B | 128 B | 512 B | 节拍 ISR |
| 10 KiB | 1024 B | 384 B | 1024 B | 独立定时器线程，栈 1280 B |
| 大于 10 KiB | 1536 B | 384 B | 1024 B | 独立定时器线程，栈 1280 B |

在支持 M/U 的型号上，启用 `WCH_USER_MODE` 且 RAM 不超过 12 KiB 时，[单核构建配置](../cmake/single/user-mode.cmake) 会定义 `TX_TIMER_PROCESS_IN_ISR`，省去定时器线程。此时和 2～8 KiB 的配置一样，回调使用中断栈，只能调用允许在 ISR 中使用的服务，不能等待。用户线程的两块栈另见 [M/U 与 PMP 速查](../docs/user-mode.md)。

独立启动栈在 [memory()](../tools/single/prepare.py) 划分。切换 `WCH_TIM` 见[节拍选择](../docs/threadx.md#5-接节拍和自己的外设中断)。加回调、用大局部变量或接入库后，都要重新检查栈余量。

## H4 定时器

[ch32h4_timers.h](ch32h4_timers.h) 默认将 `WCH_V3F_TIM` 和 `WCH_V5F_TIM` 设为 `WCH_TIM_SYSTICK`（255），V3F 用 SysTick0，V5F 用 SysTick1。用 SysTick 作时基时，内核启动后禁止调用原厂 SDK 的 `Delay_Init`、`Delay_Us` 和 `Delay_Ms`，它们会改写 SysTick 寄存器。线程内延时用 `tx_thread_sleep()`。

CMake 参数可以覆盖头文件的默认值。下面的命令让两个核分别用 TIM6 和 TIM7。

```powershell
cmake --preset dual-release -DWCH_V3F_TIM=6 -DWCH_V5F_TIM=7
cmake --build --preset dual-release
```

可选值为 `systick`（`255`）或 `2` 到 `7`（TIM2～TIM7）。CMake 不允许两个核选择同一个硬件 TIM。手工构建 AMP 时，[timer_select.h](../soc/ch32h4/timer_select.h) 也会检查两个核的 TIM 编号是否冲突。要恢复 `ch32h4_timers.h` 中的默认值，把两个参数都设回 `auto`。

```powershell
cmake --preset dual-release -DWCH_V3F_TIM=auto -DWCH_V5F_TIM=auto
```

## FileX 和 LevelX

[fx_user.h](fx_user.h) 设置 FileX 扇区缓存上限，[RAM 盘](../docs/filex.md)和 [NOR 卷](../docs/levelx.md)共用这项配置。H4 默认缓存 8 个扇区，其他目标默认 4 个。库和应用都要定义 `FX_INCLUDE_USER_DEFINE_FILE`，否则 `FX_MEDIA` 布局可能不同。

[lx_user.h](lx_user.h) 由 `LX_INCLUDE_USER_DEFINE_FILE` 启用。库和应用统一定义 `LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE`，让每个回调通过控制块找到所属分区。NOR 卷关闭扩展缓存，全部读操作经过驱动，不能打开 `LX_DIRECT_READ`。运行 NOR 示例前先核对 [V307RC](../soc/ch32v30x/README.md#ch32v307rc-内部-flash) 或 [H417QEU6](../boards/dual/README.md#片内-flash-存储分区) 的分区。

## USBX 设备

[ux_user.h](ux_user.h) 统一设置设备容量、端点缓冲区和 CDC ACM 策略。[USBX 构建入口](../cmake/usbx.cmake)按示例选择设备类，调整音视频和复合设备的容量。纯 CDC ACM 使用应用提供的缓冲区。[连续回显](../examples/USBX/Device/CdcAcmEcho/README.md#连续回显)关闭 `UX_DEVICE_CLASS_CDC_ACM_WRITE_AUTO_ZLP`，发送线程按需补 ZLP。

| 目标 | 控制线程栈 | 缓冲区和设备口 |
| --- | --- | --- |
| H417 | 4 KiB | P1 全速与 P2 高速都独占 TIM6，运行 USBX 的核可保留默认的 SysTick。V5F 高速设备用 `WCH_USBHS_DMA` 把静态缓冲放在共享 SRAM 的 `.usb_dma` 段，启动代码不清零 |
| X315 | 连续回显 2 KiB，其余 4 KiB | USBHS 直接用普通 SRAM |
| V317 | 开启优化的全速设备 1 KiB，其余 1.5 KiB | 每个镜像选择 USBFS 或 USBHS，复合设备共用 USBHS |
| CH585M | 3 KiB | USBFS 和 USBHS 都用普通 SRAM |
| CH592F | 开启优化时 1 KiB，关闭时 1.5 KiB | 只用 USBFS |

默认支持一个类、两个接口和三个非控制端点，EP0 数据阶段最多 256 B。USBHS 可通过 `UX_MAX_DEVICE_ENDPOINTS` 调整端点上限，详见[并行读取](../ports/usbx/usbhs/README.md#并行读取)。[USBFS 驱动](../ports/usbx/usbfs/README.md)仍只使用 EP1 至 EP3。修改描述符或设备类时须同时核对端点编号和内存池容量。

## SSH

[SSH 配置](ssh/README.md)用于复现历史 H417 客户端工程。当前 NetX 示例不依赖 wolfSSH 和 wolfCrypt。
