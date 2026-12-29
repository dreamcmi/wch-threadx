<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32H417 的 ThreadX 用户配置与节拍定时器选择。 -->

# H4 双核配置（`configs/dual/`）

V3F 和 V5F 两个调度器共用这两个头文件，但编出来的镜像各自独立运行、互不共享内存对象：

- [tx_user.h](tx_user.h)：ThreadX 官方支持的用户配置钩子（由 `TX_INCLUDE_USER_DEFINE_FILE` 自动包含）。目前设了三项：
  - `TX_TIMER_TICKS_PER_SECOND = 1000UL`（1 ms 一个系统节拍，即 1 kHz）。
  - `TX_TIMER_THREAD_STACK_SIZE = 2048`（把系统定时器线程栈从默认的 1024 B 调大到 2 KiB，在单精度浮点模式和带回调的业务下更保险）。
  - `TX_ENABLE_STACK_CHECKING`（开启线程栈检查，创建线程时自动填色并在运行时查溢出，方便早期排错；量产追求极限性能时可以酌情关掉）。
- [wch_timers.h](wch_timers.h)：指定两核默认使用的 RTOS 时基：
  - `WCH_V3F_TIM = WCH_TIM_SYSTICK`（255，使用 V3F 的 `SysTick0`）
  - `WCH_V5F_TIM = WCH_TIM_SYSTICK`（255，使用 V5F 的 `SysTick1`）
  - 默认使用各核自带的 SysTick，释放全部硬件 TIM 给应用外设。
  - **注意**：使用 SysTick 作为 RTOS 时基时，内核启动后严禁调用原厂 SDK 的 `Delay_Init` / `Delay_Us` / `Delay_Ms`（会改写 SysTick 寄存器导致 RTOS 节拍停振或异常），任务内延时请使用 `tx_thread_sleep()`。

## H417 SSH 客户端

[SSH 配置](ssh/README.md)用于复现历史工程。当前 NetX 示例不依赖 wolfSSH 和 wolfCrypt。

## H417 文件系统与存储

[fx_user.h](fx_user.h) 和 [lx_user.h](lx_user.h) 分别配置 FileX 与 LevelX。库和应用需使用相同的配置头。运行片内 NOR 示例前请核对[分区和运行模式](../../boards/dual/README.md#片内-flash-存储分区)。

## H417 USBX 设备

[ux_user.h](ux_user.h) 引入[共用设备配置](../ux_device_common.h)，为 H417 的控制线程预留 4 KiB 栈。[USBX 构建入口](../../cmake/usbx.cmake)根据示例选择设备类，并为音视频或复合设备调整接口、端点与控制请求容量。纯 CDC ACM 使用应用缓冲。P2 的[连续回显](../../examples/USBX/Device/CdcAcmEcho/README.md#连续回显)关闭 `UX_DEVICE_CLASS_CDC_ACM_WRITE_AUTO_ZLP`，由发送线程按需补包。复合设备的缓冲策略见[设备示例说明](../../examples/USBX/README.md)。

[P1 全速](../../ports/usbx/usbfs/README.md)和 [P2 高速](../../ports/usbx/usbhs/README.md)示例都独占 TIM6 检测包间空闲。保持各核默认 SysTick 即可。P2 在 V5F 运行时，给静态 DMA 缓冲标注 `WCH_USBHS_DMA`，使其进入[链接脚本](../../cmake/dual/usbx.cmake)指定的共享 SRAM。该段不由启动代码清零。

## 怎么临时换节拍定时器

除了直接改 `wch_timers.h`，也可以在 CMake 配置时用命令行参数覆盖（命令行显式参数优先级高于头文件）：

```powershell
cmake --preset dual-release -DWCH_V3F_TIM=6 -DWCH_V5F_TIM=7
cmake --build --preset dual-release
```

可选值为 `systick`（`255`）或 `2` 到 `7`（TIM2～TIM7）。当两核都选硬件 TIM 时不能选同一个编号，否则 CMake 和 `timer_select.h` 都会报错。切回读取 `wch_timers.h` 的默认设置，将两个参数改回 `auto` 即可：

```powershell
cmake --preset dual-release -DWCH_V3F_TIM=auto -DWCH_V5F_TIM=auto
```

修改定时器或 `tx_user.h` 中的宏后，重新构建完整预设，让两核和引导程序使用同一配置。使用 MRS3 时还要重新运行 `tools/mrs.py` 导出工程。
