<!-- SPDX-License-Identifier: Apache-2.0
     @file netxduo.md
     @brief NetX Duo 在 WCH CH32V307 / CH32V317 上的适配情况、实测效果与移植方法。 -->

# NetX Duo 以太网协议栈

## 适配情况

当前适配 Eclipse ThreadX NetX Duo `v6.5.2.202603b_rel`，运行在纯 M 态单核上，支持两块带片内 PHY 的开发板（外部晶振 8 MHz，HCLK 96 MHz）：CH32V307VCT6 走片内 10M PHY（10BASE-T，PLL3 60 MHz），CH32V317WCU6 走片内 RMII 10/100M PHY（PLL3 100 MHz）。当前只启用单接口 IPv4（ARP、ICMP Ping、UDP、TCP），没开 IPv6、VLAN、组播和 DHCP。

代码拆成三层，换芯片或换外置 PHY 不用动整套驱动：

| 层级 | 文件 | 职责 |
| --- | --- | --- |
| NetX 驱动层 | [ports/netxduo/eth/netx_driver.c](../ports/netxduo/eth/netx_driver.c)、[netx_driver.h](../ports/netxduo/eth/netx_driver.h) | 处理 NetX 驱动命令、16 字节链式 DMA 描述符和 `NX_PACKET` 包所有权，V307 和 V317 共用 |
| 芯片公共层 | [soc/single/ch32v30x/ethernet.h](../soc/single/ch32v30x/ethernet.h)、[ethernet_common.c](../soc/single/ch32v30x/ethernet_common.c) | 读出厂 MAC、封装带超时判断的 MDIO 读事务、MAC 复位和帧格式，处理 V307 0x10 硅片 RBU 恢复 |
| 板级 PHY 层 | [boards/single/ch32v307/ethernet.c](../boards/single/ch32v307/ethernet.c) / [boards/single/ch32v317/ethernet.c](../boards/single/ch32v317/ethernet.c) | 引脚、PLL3 时钟、PHY 复位和 10 ms 周期的链路协商与掉线重连 |

这版 NetX Duo 没有单独的 RV32 端口。仓库核对 SHA-256 后复用了官方 `ports/cortex_m3/gnu/inc/nx_port.h`，里面全是标准 32 位小端 C 类型和 GCC 字节序内建函数，不涉及 Cortex-M 汇编，在青稞上可以直接编过。

收发都走链式 DMA 零拷贝。收包时 DMA 直接写到 `NX_PACKET` 数据区偏移 +2 字节处，越过 14 字节以太头刚好让 IP / ARP 首地址 4 字节对齐；发单个连续包直接在预留区填以太头交 DMA，遇到多段包链才另取一包合并。ETH 中断（IRQ77）经 `WCH_THREADX_IRQ` 进 `wch_eth_isr()`，只清中断并通知 IP 线程延后处理。

两块板都按 32 KiB RAM 布局，包池容量很紧：主池每包 1536 B，V307 配 9 个包和 4 个 TX 槽，V317 配 11 个包和 8 个 TX 槽，各常驻 4 个 RX 槽。TCP 窗口按字节计，连续短包可能在窗口用完前吃干包池，导致对端 ACK 进不来。示例把主池低水位设成了 `2`，紧张时 TCP 会通告零窗口，另挂 4 个 80 B 辅助控制包专门给 TCP 控制报文和 ARP 用。

V317 百兆模式额外开了三处优化：IP 线程里收到 IPv4 直接调 `_nx_ip_packet_receive()` 省掉一次排队；启用片内 MAC 的 TCP / UDP 硬件接收校验（按 RFC 768 兼容零校验和的未分片 UDP）；发送校验和交给 NetX 算，并关掉发送存储转发，DMA 填到 FIFO 阈值就直接开始发。另外，实板测到 V307 片内 PHY 在 CPU 空闲执行 `wfi` 时会丢收包进度，所以两个网络示例都固定定义了 `TX_NO_WFI`，空闲开中断轮询，功耗会相应高一些。

## 适配效果

以下数据全部来自实板网线直连 Windows 电脑有线口（自动协商），使用 WCH GCC 12.2.0、Release `-O3`、`rv32imac/ilp32`、96 MHz HCLK、32 KiB RAM。速率按单向有效载荷计算（收发只计一次），主机逐字节核对。

CH32V307VCT6（片内 10M PHY）直连通过了 ICMP 禁分片 1～1472 B（10/10）、UDP 混合 5000 包加满载 5000 包（满载逐包回显 4.358 Mbps）、TCP 64 次短连接和 4 MiB 连续回显（6.116 Mbps），TCP 空闲 30 s 自动断连与重连正常。向驱动 RAM 注入 2 次 DMA 总线错误后，均能停 MAC、收回在途包并重新协商恢复，包池无泄漏。

CH32V317WCU6（片内 RMII，协商 100 Mbps 全双工）的实测结果如下：

| 测试项 | 实测结果 | 条件与说明 |
| --- | --- | --- |
| TCP 连续回显（16 MiB × 3 轮） | 中位数 **92.82 Mbps** | 单连接并发收发，无丢包无重传 |
| TCP 连续回显（64 MiB） | **92.905 Mbps** | 占百兆以太网理论单向上限（94.93 Mbps）的 97.9% |
| UDP 满包回显（1472 B，6 包在途，10 万包） | **94.801 Mbps** | 占理论上限（95.71 Mbps）的 99.0%，无乱序无错包 |
| 逐包往返延迟（满长 UDP 1472 B） | P50 **0.387 ms** / P99 **0.494 ms** | 变长 UDP 为 P50 0.134 ms / P99 0.434 ms |
| 短包突发（`TCP_NODELAY` 512 B 连续写 128 KiB） | **20/20 完整回显** | 另测 64～8192 B 共 38 轮（9,650,176 B）全部一致，包池无泄漏 |
| MDIO 超时与 PHY 掉电恢复 | 全部自动恢复 | 模拟 MDIO 持续忙超时后 500 ms 重配、约 2.5 s 恢复百兆全双工；模拟 PHY 掉电同样自动重连 |
| 其他配置 | 已上板通过 | Debug 版、以及 TIM6 + 硬浮点 + TraceX（1536 B / 13 项，RAM 余 48 B）均通过回显 |

短包突发虽然不再提前断连，仍会触发零窗口和重传，8 KiB 分块写入在 10.5～13.3 Mbps 之间波动，不能拿 92.8 Mbps 的大流速率代表小块收发。此外，目前只测了单根网线直连电脑，还没测接交换机多机、人工物理拔插网线和长时间老化；V307 的连续短段压测也没补，多段包链合并分支在常规回显中未触发。

## 如何移植代码到自己的项目中

### 1. 先在本仓库跑通直连回显

用带 8 MHz 晶振的开发板，拿网线把板子内置 PHY 网口直连电脑有线网卡。网卡保持自动获取，没有 DHCP 时 Windows 会自动分一个 `169.254.x.x/16` 地址：

```powershell
# CH32V307VCT6（IP 169.254.30.7）
python tools/fetch.py --target ch32v307vct6 --netx
cmake --preset single-netx
cmake --build --preset single-netx

# CH32V317WCU6（IP 169.254.31.7）
python tools/fetch.py --target ch32v317wcu6 --netx
cmake --preset single-netx-v317
cmake --build --preset single-netx-v317
```

烧录 `single.bin` 后，先执行 `ping -4 169.254.31.7`（V307 换 `.30.7`），再往 UDP 或 TCP 5007 端口发字节就会原样回显。导出 MRS3 工程运行 `python tools/mrs.py build/examples/single-netx-v317`。

### 2. 手动搬进你自己的工程

前提是工程里已经跑通 [ThreadX](threadx.md)，板子带 8 MHz 外部晶振且系统时钟（HCLK）配到 96 MHz。

#### 第一步：准备文件

- NetX Duo 官方源码（`v6.5.2.202603b_rel`）：头文件路径加 `common/inc` 和 `ports/cortex_m3/gnu/inc`（把里面的 `nx_port.h` 放到工程头文件路径即可），源文件编入 `common/src/*.c`，配合 `-ffunction-sections -fdata-sections -Wl,--gc-sections` 裁掉未用到的协议。
- 本仓库网络驱动：共用 `ports/netxduo/eth/netx_driver.c`、`ports/netxduo/eth/netx_driver.h`、`soc/single/ch32v30x/ethernet.h`、`soc/single/ch32v30x/ethernet_common.c`；板级二选一拷 `boards/single/ch32v307/ethernet.c`（V307 10M）或 `boards/single/ch32v317/ethernet.c`（V317 百兆 RMII）。板级代码用到了 1 kHz 单调计数 `wch_ticks`（来自 `tick.c`），V317 里的短等待 `wait_us()` 按 96 MHz 计算，主频不同记得改。
- 原厂 EVT 外设库：编入 `ch32v30x_eth.c` 和 `ch32v30x_rcc.c`；V307 另加 `ch32v30x_dbgmcu.c`，V317 另加 `ch32v30x_gpio.c`。

#### 第二步：统一配置编译宏

下面这些宏会影响 NetX 控制块结构体布局，协议栈、驱动和应用三处必须完全一致，少配一个就会运行时跑飞：

- V307 和 V317 共用：`TX_NO_WFI`（关掉空闲 `wfi`，防止内置 PHY 停收）、`NX_DISABLE_IPV6`、`NX_DRIVER_DEFERRED_PROCESSING`、`NX_ENABLE_LOW_WATERMARK`、`NX_ENABLE_DUAL_PACKET_POOL`、`NX_IP_PERIODIC_RATE=TX_TIMER_TICKS_PER_SECOND`
- V317 额外增加：`WCH_NETX_V317`、`NX_TCP_MAXIMUM_TX_QUEUE=4`、`NX_ENABLE_INTERFACE_CAPABILITY`

#### 第三步：绑定 ETH 中断

在大写 `.S` 汇编文件里接管 ETH 中断（IRQ77），不要写带 `interrupt` 属性的 `ETH_IRQHandler`：

```asm
#include "wch_irq.h"
    WCH_THREADX_IRQ ETH_IRQHandler, wch_eth_isr
```

#### 第四步：按顺序初始化并轮询 PHY

初始化顺序照 [examples/single/netx.c](../examples/single/netx.c) 来：

1. 在 `tx_application_define()` 中先调 `nx_system_initialize()`，创建网络线程。
2. 在网络线程里建主包池（每包载荷用 `WCH_NETX_PAYLOAD` 即 1536 B，缓冲 `_Alignas(16)`），紧接着调 `nx_packet_pool_low_watermark_set(&pool, 2)`；再建辅助控制包池（4 × 80 B）。
3. 调 `nx_ip_create(&ip, "net", IP地址, 子网掩码, &pool, wch_netx_driver, ip_stack, sizeof(ip_stack), 3)`，随后调 `nx_ip_auxiliary_packet_pool_set(&ip, &control_pool)`，再按需启用 ARP、ICMP、UDP、TCP。
4. 在应用线程里每隔约 10 ms 调用一次链路维护命令：

```c
ULONG link;
nx_ip_driver_direct_command(&ip, WCH_NETX_POLL, &link);
```

PHY 协商、极性校正和断线重连都在这个命令里借 NetX 内部锁串行执行，不要在中断或其他线程里直接读写 PHY 寄存器。

#### 第五步：适配自己板子时的注意点

V307 和 V317 都会占用 `PLL3` 和 `PREDIV2`。V317 片内 RMII 固定占了 `PD8(MDIO)`、`PE15(MDC)`、`PE8(TXEN)`、`PE10/PE11(TXD1/0)`、`PE12(REFCLK)`、`PE9(CRSDV)`、`PE13/PE14(RXD1/0)`，应用不要复用这些引脚。

接入局域网或交换机时，把 `169.254.x.x/16` 换成自己的 IP、子网掩码和默认网关，并按局域网设备数调大 ARP 缓存（示例只留了 3 项）。部分开发板出厂 MAC 区为全 `FF`，`ethernet_common.c` 会退回固定本地地址，多块板子接同一交换机前要分别配不同的单播 MAC。

如果板子外接独立 PHY（如 DP83848 / LAN8720），`ports/netxduo/eth/netx_driver.c` 可以直接复用，只需按外置 PHY 重写板级 `wch_eth_init()`、`wch_eth_link()`、`wch_eth_stop()` 和引脚初始化。若换到带数据缓存的芯片，还要在 `netx_driver.c` 的 DMA 交接处补缓存清理与失效操作。

另外，用 WCH-LinkE 中途重连运行中的 V317 时，OpenOCD 可能关掉 HSE 导致 PLL3 无法锁定、网口无法重新协商。可查 `RCC->CTLR` 的 `HSERDY` 和 `PLL3RDY`，调试时尽量在同一会话内执行 `reset halt` 后再 `resume`，避免反复重连。
