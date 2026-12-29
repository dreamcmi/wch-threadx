<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核 ThreadX 的内存分档和节拍配置。 -->

# 单核配置

[tx_user.h](tx_user.h) 设置 1000 Hz 系统节拍，所有档位都保留 `TX_ENABLE_STACK_CHECKING`。`WCH_RAM_KB` 来自料号清单。

[fx_user.h](fx_user.h) 把 FileX 的扇区缓存上限设为 4，[RAM 盘](../../docs/filex.md)和 [NOR 卷](../../docs/levelx.md)共用。库和应用都要定义 `FX_INCLUDE_USER_DEFINE_FILE`，否则两边的 `FX_MEDIA` 布局可能不同。

[lx_user.h](lx_user.h) 由 `LX_INCLUDE_USER_DEFINE_FILE` 启用。库和应用统一定义 `LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE`，让每个回调通过控制块找到所属分区。NOR 卷关闭扩展缓存，全部读操作经过驱动，不能打开 `LX_DIRECT_READ`。

[ux_user.h](ux_user.h) 由 [USBX 构建入口](../../cmake/single/usbx.cmake) 启用。[公共配置](../ux_device_common.h)为纯 CDC ACM 启用同步零拷贝接口，缓冲由应用提供。

CH585M 的 USBFS 和 USBHS 都为控制线程分配 3 KiB 栈，DMA 缓冲放在普通 SRAM 中。CH592F 只用 USBFS，开启编译优化时为控制线程分配 1 KiB 栈，关闭优化时分配 1.5 KiB。X315 使用 USBHS，DMA 缓冲放在普通 SRAM 中。V317 每次选择 USBHS 或 USBFS 单个控制器，复合设备的多个接口共用 USBHS。

每套栈默认支持一个类、两个接口和三个非控制端点，EP0 数据阶段最多 256 B。USBHS 可通过 `UX_MAX_DEVICE_ENDPOINTS` 调整端点上限，详见[并行读取](../../ports/usbx/usbhs/README.md#并行读取)。[USBFS 驱动](../../ports/usbx/usbfs/README.md)仍只使用 EP1 至 EP3。修改描述符或设备类时须同时核对端点编号和内存池容量。

| RAM 容量 | 中断栈 | 空闲栈 | `TX_MINIMUM_STACK` | 纯 M 态软件定时器回调 |
| --- | ---: | ---: | ---: | --- |
| 2 KiB | 384 B | 96 B | 384 B | 节拍 ISR |
| 4～8 KiB | 640 B | 128 B | 512 B | 节拍 ISR |
| 10 KiB | 1024 B | 384 B | 1024 B | 独立定时器线程，栈 1280 B |
| 大于 10 KiB | 1536 B | 384 B | 1024 B | 独立定时器线程，栈 1280 B |

在支持 M/U 的型号上，启用 `WCH_USER_MODE` 且 RAM 不超过 12 KiB 时，[单核构建配置](../../cmake/single/user-mode.cmake) 会定义 `TX_TIMER_PROCESS_IN_ISR`，省去定时器线程。此时和 2～8 KiB 的配置一样，回调使用中断栈，只能调用允许在 ISR 中使用的服务，不能等待。用户线程的两块栈另见 [M/U 与 PMP 速查](../../docs/user-mode.md)。

独立启动栈在 [memory()](../../tools/single/prepare.py) 划分。切换 `WCH_TIM` 见[节拍选择](../../docs/threadx.md#5-接节拍和自己的外设中断)。加回调、用大局部变量或接入库后，都要重新检查栈余量。
