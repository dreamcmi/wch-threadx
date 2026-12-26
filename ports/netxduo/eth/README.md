<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief WCH ETH MAC 的 NetX Duo 接口、链式 DMA 和包所有权。 -->

# WCH ETH MAC 端口

[netx_driver.h](netx_driver.h) 声明传给 `nx_ip_create()` 的 `wch_netx_driver`、包池载荷空间和 PHY 维护命令。[netx_driver.c](netx_driver.c) 处理单个物理接口和 IPv4 单播、广播。当前不处理 IPv6、VLAN 和组播。示例见[直连回显](../../../examples/single/README.md#netx-duo-直连回显)。

## 中断与链路

- [单核向量](../../../soc/single/vectors.S) 通过统一的 ThreadX 入口调用 `wch_eth_isr()`。ISR 确认中断并调用 `_nx_ip_driver_deferred_processing()`，包处理在 IP 线程的 `NX_LINK_DEFERRED_PROCESSING` 命令内完成。
- [芯片层](../../../soc/single/ch32v30x/README.md) 通过 `ethernet.h` 提供 ETH 寄存器定义、收发选项、MAC 初始化和 PHY 接口。端口使用 16 字节链式描述符，按 OWN 位交接缓冲区。
- 应用线程约每 10 ms 调用 `nx_ip_driver_direct_command()` 发送 `WCH_NETX_POLL`，与 IP 线程共用 NetX 的互斥保护。[V307](../../../boards/single/ch32v307/README.md) 和 [V317](../../../boards/single/ch32v317/README.md) 各自推进协商。断链、PHY 读取失败、DMA 总线错误或发送下溢时先停 MAC，再收回所有在途包，重建描述符后重新协商。

## 包和 DMA

收发描述符表分别按 16 字节对齐。DMA 接管前用 `fence iorw, iorw` 保证地址、长度和数据已发布，CPU 看到 OWN 清零后再读取结果。移植到有数据缓存的芯片时需另行核对缓存一致性。

- 收包直接写到 `NX_PACKET` 数据区偏移 2，越过 14 字节以太头后 IP 或 ARP 首地址按 4 字节对齐。只接收首尾完整且未报错的帧，长度扣除 4 字节 FCS。投递前用新包替换 DMA 槽位，分配失败则丢弃当前帧并复用原包。
- 发送直接在包的预留区写入以太头。单个连续包的载荷无需复制，DMA 发送完成后调用 `nx_packet_transmit_release()`。硬件要求一帧只用一个发送描述符和一个缓冲区，遇到多段包链时才另取一包合并。
- 主池每包有 1536 字节载荷空间，4 个 RX 槽常驻，TX 槽按需持包。V307 有 9 个主池包和 4 个 TX 槽。V317 有 11 个主池包和 8 个 TX 槽，TCP 最多保留 4 个未确认段。包池紧张时，换包前再次检查发送描述符，回收 DMA 已归还的包。调试时可看 `stats` 的收发、错误、分配失败、合并包链和重启次数。

TCP 窗口按字节计量，多个短段可能在窗口用完前占满包池，导致对端 ACK 无法换包递交。示例用 `nx_packet_pool_low_watermark_set()` 将主池低水位设为 2。低于该值时，NetX 可拒收新数据并通告 TCP 零窗口，待空包恢复后继续接收。UDP 在需要排队时也会检查水位。此阈值不保证始终空闲两个包。

示例用 `nx_ip_auxiliary_packet_pool_set()` 另挂 4 个载荷为 80 字节的小包，供 TCP 控制报文和 ARP 优先使用。辅助池用完后 NetX 会尝试主池。接收 DMA 始终从主池换包，连续数据仍走原来的零拷贝路径。突发短段仍可能引发重传，判断是否断流应核对回显内容和连接状态。

## V317 百兆收发

在 IP 线程执行驱动延后处理时，V317 调用 `_nx_ip_packet_receive()` 直接递交 IPv4 包，省去二次排队。ARP 仍交给延后接收队列。不可从 ETH 中断直接调用这条 IPv4 路径。

V317 仅向 NetX 声明 TCP 和 UDP 的接收校验能力。按参考手册表 27-18 检查每帧 RDES0 的 FT、IPHCE、PCE，三位为 `100` 时通过。示例不重组 IP 分片，驱动拒收分片的 TCP 和 UDP。片内 MAC 也会将省略校验和的 IPv4 UDP 报文标为 `101`。按 [RFC 768](https://www.rfc-editor.org/rfc/rfc768.html)，仅在 IP 和 UDP 长度有效且 UDP 校验和字段为零时接受这种报文。IPv4 头和 ICMP 仍由 NetX 校验。

发送校验和由 NetX 计算。关闭发送存储转发后，DMA 填充 FIFO 到阈值即可开始发送，无需等整帧入队。若改用硬件发送校验和，须按参考手册第 27.1.8 节同时复核发送描述符及存储转发设置。

## 官方依据

按 [NetX Duo 驱动接口说明](https://github.com/eclipse-threadx/rtos-docs/blob/main/rtos-docs/netx-duo/chapter5.md) 和同版 `common/src/nx_ram_network_driver.c` 处理命令和包所有权。MAC 和描述符约束见 [CH32FV2x_V3xRM](https://www.wch.cn/downloads/CH32FV2x_V3xRM_PDF.html) 第 27.1.6、27.1.8 节。PHY 流程见 [CH32V307EVT-3.22](https://www.wch.cn/downloads/CH32V307EVT_ZIP.html) 的 `EVT/EXAM/ETH/MAC_RAW/ETH_Driver/`。只有 `eth_driver_10M.c` 对 V307 的 0x10 修订版使用接收缓冲区不可用的特殊恢复流程，`eth_driver_CH32V317.c` 直接恢复接收轮询。
