<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief WCH USBFS 全速设备控制器的启动、端点与传输约定。 -->

# USBFS 全速设备控制器

[ux_dcd_wch_usbfs.h](ux_dcd_wch_usbfs.h) 声明启动函数、板级时钟回调和中断入口。[ux_dcd_wch_usbfs.c](ux_dcd_wch_usbfs.c) 实现 USBX 设备控制器驱动（DCD）。寄存器与时序依据《CH32FV2x_V3x 参考手册》第 23 章及 [CH32V307EVT-3.22](https://www.wch.cn/downloads/CH32V307EVT_ZIP.html) 的 `USB/USBFS/DEVICE/SimulateCDC`、`CH372Device_Double_Buffering` 示例。

## 接入

1. [构建配置](../../../cmake/single/usbx.cmake) 为 USBFS 设备栈和应用定义 `WCH_USBX_FS`。[示例](../../../examples/single/usbx.c) 在线程中依次初始化 USBX 内存池、全速设备框架和设备类，再调用一次 `wch_usbfs_start()`。双口构建给 USBFS 单独的 USBX 对象、内存池和类实例，两个端口共用 ThreadX。
2. [板级回调](../../../boards/single/ch32v317/usbfs.c) 提供 48 MHz 时钟并设置中断优先级。启动时先复位协议引擎，使用 ThreadX 睡眠等待，准备 EP0 后开启中断、内部上拉和物理端口。驱动只操作 USBFS 寄存器，复位过程中保持共享时钟运行。
3. [统一中断入口](../../../soc/single/vectors.S) 调用 `wch_usbfs_isr()`。USBFS 通过同一个传输中断上报 SETUP、IN 和 OUT，驱动按令牌区分事务。SETUP 和控制写数据暂存在独立缓冲区，由优先级 3 的控制线程调用 USBX。控制读按 64 B 分包，SET_ADDRESS 在状态包成功发出后生效。

USBFS 只使用全速设备框架。设备限定符和另一速度配置请求（描述符类型 6 和 7）返回 STALL。重复选择当前配置时撤销并重建全部接口。重复选择当前备用设置时只取消该接口的在途请求，清除其端点 HALT 并恢复 DATA0。查询端点状态时校验完整地址和方向。

## 端点和 DMA

| 示例地址 | 用途 | 最大包长 |
| --- | --- | --- |
| EP0 | 控制传输，数据阶段容量见 [ux_user.h](../../../configs/single/ux_user.h) | 64 B |
| 0x01 | 批量 OUT，主机写入 | 64 B |
| 0x82 | 批量 IN，主机读取 | 64 B |
| 0x83 | CDC ACM 预留的中断 IN | 16 B |

USBFS 每个端点号只有一个 DMA 基址。按手册表 23-4，双缓冲模式要求两块相邻的 64 B 区域，由 DATA 位选择。驱动使用单缓冲模式，逐包把基址直接指向应用数据。这样，前一个请求以 DATA0 结束时，下一个请求可以从新缓冲区首地址发送或接收 DATA1。成功事务后由软件翻转 DATA 位，OUT 同步位不匹配时丢弃重传包。更新下一包的 DMA 地址、长度和响应后才清除中断标志，解除 `INT_BUSY`。

- 每个数据端点号只允许一个方向、一个同步请求。缓冲区须位于 DMA 可访问的 SRAM，按 4 字节对齐。OUT 容量必须是 64 B 的非零整数倍。IN 允许短尾包，按 USBX 请求追加零长度包。完成或取消前不得复用缓冲区。
- 示例的收发线程使用抢占阈值 3，避免在查找端点和提交请求之间被控制线程拆除接口。更改线程优先级时要一并核对阈值。
- 超时、暂停或取消时，先等待协议引擎空闲并切换到 NAK，再次确认在途事务已结束。已确认但尚未进中断的包计入实际长度。总线复位会立即禁用数据端点，再由控制线程撤销类和挂起请求。
- 若协议引擎持续忙，驱动禁用 USBFS 端口和 DMA，强制复位并读回确认。控制线程撤销旧连接，等待 600 ms 后重新连接。若无法确认 DMA 已停止，驱动以 `WCH_FAULT_USBFS_DMA` 停机，防止应用复用仍由硬件持有的缓冲区。

当前支持设备控制、批量和中断传输。未实现等时传输、远程唤醒、同号双向数据端点或 USB Host。
