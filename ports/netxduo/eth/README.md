<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief WCH ETH MAC 的 NetX Duo 接口、DMA 描述符和包所有权。 -->

# WCH ETH MAC 端口

[netx_driver.h](netx_driver.h) 声明传给 `nx_ip_create()` 的 `wch_netx_driver`、包池载荷空间（默认 `1536`，可由构建覆写）和 PHY 维护命令。[netx_driver.c](netx_driver.c) 处理单个物理接口的 IPv4 单播、广播和可选组播。[H417 双栈客户端](../../../examples/dual/README.md#双栈和加密客户端)还收发以太类型 `0x86dd`，用完整目的 MAC 核对 IPv6 的 `33:33` 组播及 IPv4 组播，协议栈继续核对 IP 地址。当前不处理 VLAN。回显示例见[单核](../../../examples/single/README.md#netx-duo-直连回显)与[双核](../../../examples/dual/README.md#netx-duo-直连回显)。

## 中断与链路

- [单核向量](../../../soc/single/vectors.S)与[双核向量](../../../soc/dual/vectors.S)通过统一的 ThreadX 入口调用 `wch_eth_isr()`。ISR 确认中断并调用 `_nx_ip_driver_deferred_processing()`，包处理在 IP 线程的 `NX_LINK_DEFERRED_PROCESSING` 命令内完成。
- [CH32V30x 芯片层](../../../soc/single/ch32v30x/README.md)与[H4 双核芯片层](../../../soc/dual/README.md)通过 `ethernet.h` 提供 ETH 寄存器定义、收发选项、MAC 初始化和 PHY 接口。端口使用 16 字节描述符，按 OWN 位交接缓冲区。发送及 V307 / V317 接收用链式描述符，H417 接收采用连续环。
- 应用线程约每 10 ms 调用 `nx_ip_driver_direct_command()` 发送 `WCH_NETX_POLL`，与 IP 线程共用 NetX 的互斥保护。[V307](../../../boards/single/ch32v307/README.md)、[V317](../../../boards/single/ch32v317/README.md) 和 [H417](../../../boards/dual/README.md) 各自推进协商。断链、PHY 读取失败、DMA 总线错误或发送下溢时先停 MAC，再收回所有在途包，重建描述符后重新协商。

## IPv4 组播

启用 `WCH_NETX_MULTICAST` 时，驱动接受 `NX_LINK_MULTICAST_JOIN` 和 `NX_LINK_MULTICAST_LEAVE`。本版 [Addons](../../../cmake/README.md) 的 mDNS 和 UDP 模式 PTP 客户端通过 `nx_ipv4_multicast_interface_join()` 在本接口本地加入组，不发 IGMP 成员报告。若需要报告成员关系，在启动组件前先调用 `nx_igmp_enable()` 和 `nx_igmp_multicast_join()`。重复加入已登记的组只增加引用计数，无法改变之前的报告方式。组件停止后，应用还须调用 `nx_igmp_multicast_leave()` 释放自己的引用。

- 首次加入后，MAC 地址槽 1 按字节掩码接收目的地址前缀为 `01:00:5e` 的帧，地址槽 0 仍匹配本机。驱动在换包前核对完整的目的 MAC，NetX 再核对完整的 IPv4 目的地址。退出最后一组后关闭地址槽 1。
- 组播表最多容纳 `NX_MAX_MULTICAST_GROUPS` 个组，另给 IGMP 的 `224.0.0.1` 保留一项。多个组可以映射到同一个 MAC，逐组退出。链路重建保留登记，重新初始化 IP 接口时清空。
- 发送沿用 `NX_LINK_PACKET_SEND`。NetX 按目的 IPv4 地址的低 23 位映射 MAC，驱动按请求填写帧头，无需 ARP。

## PPPoE 帧收发

[组件选项](../../../cmake/README.md) `WCH_NETX_PPPOE_ROLE` 默认为 `OFF`。指定 `CLIENT` 或 `SERVER` 时，同一 MAC 可以同时收发普通 IPv4 和所选角色的 PPPoE 帧。应用须先用 `wch_netx_driver` 创建以太网接口，等待链路就绪，再把同一接口和驱动传给 `nx_pppoe_client_create()` 或 `nx_pppoe_server_create()`。保持上游的 `NX_PPPOE_CLIENT_INITIALIZE_DRIVER_ENABLE` 和 `NX_PPPOE_SERVER_INITIALIZE_DRIVER_ENABLE` 关闭，避免重复初始化和改变 ARP 映射。

- 发现帧与会话帧的 EtherType 分别为 `0x8863`、`0x8864`。驱动校验头与负载长度后，把包交给所选角色的延后接收队列，保留 `nx_packet_prepend_ptr` 前的 14 字节以太头，供上游读取对端地址。每个角色的接收入口都使用单个全局实例。应用的会话回调负责转交或释放接收包。
- `WCH_NETX_POLL` 占用命令号 51。构建系统将 `NX_LINK_PPPOE_DISCOVERY_SEND` 改为 53，`NX_LINK_PPPOE_SESSION_SEND` 仍为 52。选定角色后各单元共用 `NX_PHYSICAL_HEADER=24`，给以太头、PPPoE 头、两字节 PPP 协议号及对齐留出空间。DMA 地址和长度登记后，驱动恢复 TCP 重传队列中原包的 IP 头指针和长度。
- 启用角色只接通帧收发。要让 IP 流量经过 PPP，另选 `ppp`，先创建 `NX_PPP`，再用 `nx_ppp_driver` 挂载逻辑接口。应用负责建立会话，用 `nx_ppp_packet_send_set()` 注册的回调转发到对应会话，接收方向调用 `nx_ppp_packet_receive()`，并管理地址、路由和断线清理。以太网 MTU 为 1500 时，扣除 6 字节 PPPoE 头和 2 字节 PPP 协议号后最多可承载 1492 字节 IP 包。此版本启用 `NX_PPP_PPPOE_ENABLE` 时默认 MRU 为 1480。

## 包和 DMA

收发描述符表分别按 32 字节对齐。DMA 接管前用 `fence iorw, iorw` 保证地址、长度和数据已发布，CPU 看到 OWN 清零后再读取结果。移植到有数据缓存的芯片时需另行核对缓存一致性。

- 收包直接写到 `NX_PACKET` 数据区偏移 2，越过 14 字节以太头后 IP 或 ARP 首地址按 4 字节对齐。只接收首尾完整且未报错的帧，长度扣除 4 字节 FCS。投递前用新包替换 DMA 槽位，分配失败则丢弃当前帧并复用原包。若芯片层定义了 `WCH_ETH_RX_BYTES` 与 `WCH_ETH_RX_TAIL_PAD`（如 H417 为 `1524` + `32` 字节，防止 RX DMA 写至下一个 32 字节边界时覆写相邻 `NX_PACKET` 头），编译期会静态检查 `WCH_NETX_PAYLOAD` 空间充足。
- V307 / V317 发送直接在包的预留区写入以太头，单个连续包的载荷无需复制，DMA 发送完成后调用 `nx_packet_transmit_release()`；硬件要求一帧只用一个发送描述符和一个缓冲区，遇到多段包链时才另取一包合并。
- H417 的 ETH TX DMA 忽略 `Buffer1Addr` 低 2 位。开启 `WCH_ETH_TX_ALIGN_4=1` 后，驱动把帧复制到 32 字节对齐的独立发送槽。UDP 和控制包复制完即可归还原包，槽位仍须等 DMA 交还 OWN 后才能复用。
- H417 的 TCP 数据包通常等到 DMA 完成且协议栈收到 ACK 后再调用 `nx_packet_transmit_release()`，避免同批旧 ACK 触发虚假快速重传。发送槽满、主池达到低水位或链路轮询发现队头停留满 50 ms 时，驱动会归还已完成 DMA 的包，后续重传由协议栈管理。
- V307 / V317 主池每包有 1536 字节载荷空间，4 个 RX 槽常驻，TX 槽按需持包（V307 配 9 包和 4 个 TX 槽，V317 配 11 包和 8 个 TX 槽，TCP 最多保留 4 个未确认段）。H417 主池有 64 个 1568 字节包，其中 16 个常驻 RX，TCP 最多保留 36 个未确认段。64 个对齐 TX 槽的帧缓冲共占 96 KiB，另需描述符和指针。调试时可看 `stats` 的收发、错误、分配失败、合并包链和重启次数。

TCP 窗口按字节计量，多个短段可能在窗口用完前占满包池，导致对端 ACK 无法换包递交。示例用 `nx_packet_pool_low_watermark_set()` 将主池低水位设为 2。低于该值时，NetX 可拒收新数据并通告 TCP 零窗口，待空包恢复后继续接收。UDP 在需要排队时也会检查水位。此阈值不保证始终空闲两个包。

示例用 `nx_ip_auxiliary_packet_pool_set()` 另挂载荷为 80 字节的小包，V307 / V317 配 4 个，H417 配 8 个，供 TCP 控制报文和 ARP 优先使用。辅助池用完后 NetX 会尝试主池。接收 DMA 始终从主池换包，连续数据仍走原来的零拷贝路径。突发短段仍可能引发重传，判断是否断流应核对回显内容和连接状态。

### H417 接收游标恢复

V5F 发送长帧、同时接收短 ACK 时，ETH DMA 访问 V5F DTCM 的布局在直连压测中出现过接收空洞和描述符指针越界。V5F 网络镜像定义 `WCH_NETX_DMA_SRAM`，通过 `WCH_NETX_DMA` 将收发描述符、`tx_bounce` 和零拷贝接收主包池一起放到[系统 SRAM](../../../cmake/dual/README.md#v5f-的-netx-以太网内存)。自建应用要在传给 `nx_packet_pool_create()` 的主池存储数组上使用相同标记，仅调整 `NX_PACKET_POOL` 控制块的位置无效。控制包复制到发送槽后才交给 DMA，辅助池可留在 DTCM。

H417 启用接收存储转发和 `WCH_ETH_RX_RING`。表内各槽连续排列，每帧只用一个缓冲区，最后一槽用 RER 回到表头。保留 MAC 软复位后的零描述符间隔。遇到接收缓冲区不可用（RBU），ISR 暂时屏蔽该中断，IP 线程处理完成后核对 `DMACHRDR` 的范围和对齐，再恢复中断及接收轮询。若指针已偏离接收表，则通过现有的总线错误处理路径停止并重建 MAC。

连续接收短 TCP ACK 时，软件队头可能仍置 OWN，后面已有一个或多个完成槽。如果只等队头，后续确认会滞留在环中。H417 通过 `WCH_ETH_RX_GAP_RECOVERY` 开启检查。驱动在本轮剩余范围内找出第一个完成槽，执行内存屏障并按原顺序复核前面的槽，优先处理刚刚完成的帧。对仍归 DMA 的槽，驱动只推进软件游标，保留原描述符和接收包，下一圈再检查。每次调用最多处理一圈。

调试时可对照 `rx_head`、`ETH->DMACHRDR` 和各槽的 OWN 位。`stats.rx_gaps` 统计跨过的槽位总数，`stats.rx_max_gap` 记录最大连续间隔。实际缺包应从应用序号或 TCP 重传记录判断。

### H417 连续发送 UDP

H417 复制 UDP 数据后就归还原包，包池有余量时发送环仍可能已满。连续发包的应用线程可在分配下一包前查询 `WCH_NETX_TX_FREE`（命令号 54）。驱动在 IP 锁内回收已完成的发送槽，返回当前可用槽数。链路未就绪时返回错误。调试时 `stats.tx_full` 单列因满环而拒绝的帧数，已计入 `stats.errors`。

以下代码适合单个连续发包线程。调用返回后才能等待，避免阻塞 IP 线程处理接收和 ACK。链路维护应由其他线程继续推进。

```c
/* 在应用线程内等候空槽，最多重试约 250 ms。 */
ULONG start = tx_time_get();
for (;;)
{
    ULONG slots;
    UINT status = nx_ip_driver_direct_command(&ip, WCH_NETX_TX_FREE, &slots);
    if (status != NX_SUCCESS)
        return status;
    if (slots)
        break;
    if (tx_time_get() - start >= TX_TIMER_TICKS_PER_SECOND / 4u)
        return NX_NOT_SUCCESSFUL;
    if (tx_thread_sleep(1) != TX_SUCCESS)
        return NX_NOT_SUCCESSFUL;
}
/* 接下来分配、填充并发送一个 UDP 包，按原有规则处理发送失败。 */
```

查询不预留槽位。多个发送线程应协调突发流量，并给 ARP、ACK 等控制包留出余量。UDP 发送调用成功也无法证明对端收到数据，端到端核对应以接收端序号和内容为准。

## 百兆收发（V317 与 H417）

在 IP 线程执行驱动延后处理时，V317 与 H417 开启 `WCH_ETH_DIRECT_RX=1`，调用 `_nx_ip_packet_receive()` 直接递交 IPv4 包，省去二次排队。ARP 仍交给延后接收队列。不可从 ETH 中断直接调用这条 IPv4 路径。

两者均开启 `WCH_ETH_RX_CHECKSUM=1`，仅向 NetX 声明 TCP 和 UDP 的接收校验能力。按参考手册表 27-18 检查每帧 RDES0 的 FT、IPHCE、PCE，三位为 `100` 时通过。示例不重组 IP 分片，驱动拒收分片的 TCP 和 UDP。片内 MAC 也会将省略校验和的 IPv4 UDP 报文标为 `101`。按 [RFC 768](https://www.rfc-editor.org/rfc/rfc768.html)，仅在 IP 和 UDP 长度有效且 UDP 校验和字段为零时接受这种报文。IPv4 头和 ICMP 仍由 NetX 校验。

发送校验和由 NetX 计算。V317 和 H417 都关闭发送存储转发，DMA 填充 FIFO 到阈值即可开始发送。H417 还启用 `ETH_SecondFrameOperate_Enable`。若改用硬件发送校验和，须按参考手册同时复核发送描述符及存储转发设置。

## 官方依据

按 [NetX Duo 驱动接口说明](https://github.com/eclipse-threadx/rtos-docs/blob/main/rtos-docs/netx-duo/chapter5.md) 和同版 `common/src/nx_ram_network_driver.c` 处理命令和包所有权。MAC 和描述符约束见 [CH32FV2x_V3xRM](https://www.wch.cn/downloads/CH32FV2x_V3xRM_PDF.html) 第 27.1.6、27.1.8 节与 CH32H417 手册。PHY 流程分别见 [CH32V307EVT-3.22](https://www.wch.cn/downloads/CH32V307EVT_ZIP.html) 的 `EVT/EXAM/ETH/MAC_RAW/ETH_Driver/` 和 [CH32H417EVT-1.81](../../../manifests/versions.cmake) 的 `EVT/EXAM/ETH/ETH_CFG/` 与 `NetLib/`。只有 `eth_driver_10M.c` 对 V307 的 0x10 修订版使用接收缓冲区不可用的特殊恢复流程，`eth_driver_CH32V317.c` 与 H417 直接恢复接收轮询。
