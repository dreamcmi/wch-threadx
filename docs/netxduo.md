<!-- SPDX-License-Identifier: Apache-2.0
     @file netxduo.md
     @brief NetX Duo 在 WCH CH32V307 / CH32V317 / CH32H417 上的适配情况、实测效果与移植方法。 -->

# NetX Duo 以太网协议栈

## 适配情况

当前适配 Eclipse ThreadX NetX Duo `v6.5.2.202603b_rel`，运行在纯 M 态，支持三块带片内 PHY 的开发板：单核 `CH32V307VCT6`（片内 10M PHY，8 MHz HSE / 96 MHz HCLK / 60 MHz PLL3）、单核 `CH32V317WCU6`（片内 RMII 10/100M PHY，8 MHz HSE / 96 MHz HCLK / 100 MHz PLL3）以及双核 `CH32H417QEU6`（片内 10/100M PHY，25 MHz HSE / 100 MHz HCLK / V3F 100 MHz / V5F 400 MHz，覆盖 V3F 单核、V5F 单核与双核 AMP 三种模式）。默认回显使用单接口静态 IPv4（ARP、ICMP Ping、UDP、TCP）。[H417 双栈客户端](../examples/dual/README.md#双栈和加密客户端)另启用 IPv6、邻居发现、ICMPv6 和 DHCPv4。当前示例未启用 VLAN。

代码拆成三层，换芯片或换外置 PHY 不用动整套驱动：

| 层级 | 文件 | 职责 |
| --- | --- | --- |
| NetX 驱动层 | [ports/netxduo/eth/netx_driver.c](../ports/netxduo/eth/netx_driver.c)、[netx_driver.h](../ports/netxduo/eth/netx_driver.h) | 处理 NetX 驱动命令、16 字节 DMA 描述符和 `NX_PACKET` 包所有权，V307、V317 与 H417 共用 |
| 芯片公共层 | [soc/single/ch32v30x/ethernet.h](../soc/single/ch32v30x/ethernet.h)、[ethernet_common.c](../soc/single/ch32v30x/ethernet_common.c)；[soc/dual/ethernet.h](../soc/dual/ethernet.h)、[ethernet.c](../soc/dual/ethernet.c) | 读出厂 MAC、封装带超时判断的 MDIO 读事务、MAC 复位、帧过滤与收发选项，处理 V307 0x10 RBU 恢复与 H417 DMA 对齐/尾余量参数 |
| 板级 PHY 层 | [boards/single/ch32v307/ethernet.c](../boards/single/ch32v307/ethernet.c)、[ch32v317/ethernet.c](../boards/single/ch32v317/ethernet.c)；[boards/dual/ethernet.c](../boards/dual/ethernet.c)、[boot.c](../boards/dual/boot.c) | 引脚、时钟/ETH PLL 与 IRQ 核分配、PHY 复位和 10 ms 周期的链路协商与掉线重连 |

这版 NetX Duo 没有单独的 RV32 端口。仓库通过 [cmake/netx.cmake](../cmake/netx.cmake) 核对 SHA-256 后复用了官方 `ports/cortex_m3/gnu/inc/nx_port.h`，里面全是标准 32 位小端 C 类型和 GCC 字节序内建函数，不涉及 Cortex-M 汇编，在青稞上可以直接编过。单双核的回显应用共用 [examples/netx_echo.h](../examples/netx_echo.h)。

## Addons、NetX Secure 和 NetX Crypto

[独立 Crypto](../examples/README.md#独立运行-netx-crypto) 只需 ThreadX 和同一发行包的 `crypto_libraries`，启用 `NX_CRYPTO_STANDALONE_ENABLE`，用 `ULONG` 表示 RV32 对齐类型。独立模式不包含网络端口头。CH32H417QEU6 的构建会生成 `crypto/nx_crypto_port.h`，将 `NX_CRYPTO_RAND` 绑定到硬件 RNG。移植时需优先包含这份端口头，其他板型使用需要随机数的算法前须另配随机源。

[H417 服务](../examples/dual/README.md#netx-duo-应用服务) 将网络协议、链路管理和应用分别放在优先级 3、4、5 的线程中。管理线程维持 PHY 协商和 AMP 心跳。服务线程可以等待网络应答，或计算 TLS 握手。V5F 的 128 KiB 代码区保持原布局。为协议栈以外的缓冲区预留 RAM，服务示例改用 8 个接收槽和 16 个发送槽，下面的吞吐数据只适用于回显示例。

- [Addons](../cmake/README.md#选择-netx-duo-addons) 以组件为单位引入官方源码。默认服务组合使用 Web HTTP、DNS、SNTP 和 MQTT。Web 服务端引用 FileX，页面本身由请求回调生成。可选 mDNS 使用同一网卡的 IPv4 组播接收过滤。
- [NetX Secure](../examples/dual/netx_secure.c) 在同一库中编译协议栈、X.509、TLS 和 Crypto，使用集成模式。V3F 初始化 [H417 硬件 RNG](../soc/dual/netx_random.c)，V5F 上的协议栈和密码库共用它。随机源异常时记录故障并停止。迁移时务必保留生成的 `nx_port.h` 对 `netx_random.h` 的引用。
- 服务端示例仅提供 P-256、ECDHE-ECDSA、AES-128-GCM 和 SHA-256 这一组合。客户端校验服务器证书，服务器不要求客户端证书。演示密钥随固件存在，仅限测试。证书来源、有效期及更新方法见[凭据说明](../tools/dual/README.md)。

### 在 H417 上主动连接 TLS 服务

可以直接构建[直连客户端](../examples/dual/README.md#双栈和加密客户端)。`dual-netx-tls13` 使用 Web 和 MQTT 官方安全连接入口，共用单个服务线程并按顺序复用缓冲区。`dual-netx-dtls` 通过官方 DTLS 1.2 接口在 UDP 上建立独立会话。两个预设均验证测试 CA 签名，并核对完整叶证书。下面说明如何在自己的应用里配置 CA 信任链。

以 `dual-netx-secure` 的库和[服务线程](../examples/dual/netx_service.c)为基础，在应用中实现客户端的 `netx_service()`。该预设附带的应用是服务器，改成单向认证的客户端后只需保存受信任的 CA 公有证书。联合 mDNS 预设为了节省代码空间裁掉了 TLS 客户端。

1. 复用[示例](../examples/dual/netx_secure.c)的 TLS 初始化、套件、曲线和记录缓冲区。用 `nx_secure_tls_trusted_certificate_add()` 加入 CA，用 `nx_secure_tls_remote_certificate_allocate()` 为对端证书链分配存储。对象和缓冲区须保持到会话删除。
2. 用 `nx_secure_tls_session_time_function_set()` 接入可信 UTC 秒计时。配置 `nx_secure_tls_session_sni_extension_set()` 发送目标主机名，并通过 `nx_secure_tls_session_certificate_callback_set()` 检查服务器用途和预期的 DNS SAN。发送 SNI 不会自动完成主机名验证。
3. 依次绑定和连接 TCP，调用 `nx_secure_tls_session_start()`。握手成功后才能发送应用数据。用完调用 `nx_secure_tls_session_end()`，释放 TCP 连接与会话。连接失败时也要清理已创建的对象。

### 只读 HTTP 回调

H417 的状态页仅接受 GET 和 HEAD。其他已处理的方法返回 405，并通过 `Allow` 列出可用方法。锁定版 Web 服务器在 PUT 和 DELETE 回调已发送响应后仍会追加 200。因此仅在 `netx_addons` 示例中，[构建脚本](../cmake/netx-addons.cmake) 校验上游摘要和两处标记，在构建目录生成 `nx_web_http_server.c`。回调处理完成且未配置 FileX 介质时直接返回。其他示例选用 `web` 时使用上游原文件。

### TLS 连接关闭

按 [RFC 5246 §7.2.1](https://www.rfc-editor.org/rfc/rfc5246.html#section-7.2.1)，收到正常的 `close_notify` 后需回送关闭告警。锁定版上游在收到告警时将服务器置为错误状态，`nx_secure_tls_session_end()` 因此跳过回复，等待双向关闭的客户端可能报告意外 EOF。

[构建脚本](../cmake/netx.cmake) 核验文件摘要和唯一替换位置，在构建目录生成 `nx_secure_tls_session_receive_records.c` 副本。仅当握手已完成且收到警告级 `close_notify` 时保留状态。接收接口仍返回 `NX_SECURE_TLS_ALERT_RECEIVED`，应用核对告警后立即结束会话，交由库回送告警并清理密钥。其他错误仍走上游路径。手动移植时要用这一副本替代同名上游文件，MRS3 导出会自动选择。升级依赖后应复核上游行为。

## 直连应用的协议边界

[直连协议示例](../examples/dual/README.md#直连协议示例)按镜像分配 V5F 代码区和线程栈。IPv6 示例等待 DHCPv6 绑定后再用 `nxd_ipv6_address_get` 确认地址已通过重复地址检测。组播同时依赖 IP 层加入组和 MAC 层的组播过滤。

RTSP 的 `SETUP` 携带两个 16 位客户端端口。锁定版本将端口指针转成 `UINT *` 交给整数解析函数，32 位写操作可能覆盖相邻字段，也可能引起未对齐异常。[H417 构建适配](../cmake/netx-addons.cmake)先核对官方源文件的 SHA-256，再用对齐的 32 位局部变量接收结果、检查上界并赋给各自的 16 位端口。CMake 和 MRS3 均使用该副本。

NetX Secure 负责 TLS 1.3 和 DTLS 1.2，WebSocket 客户端使用官方 Addon，服务器在 NetX TCP 或 TLS 上处理升级和帧。CoAP/CoAPS 资源服务同时接受普通 UDP 和 DTLS 请求，限制报文长度和资源范围。SSH 与 SFTP 单独选用 [wolfSSH](../configs/dual/ssh/README.md)，只复用 NetX 的 TCP 连接和主包池。各示例的测试身份、演示账号和软件时钟仅适用于隔离的直连环境。

## 直连回显的驱动和缓冲区

收包走 DMA 零拷贝，V307 / V317 使用链式描述符，H417 使用[连续接收环](../ports/netxduo/eth/README.md#h417-接收游标恢复)。DMA 直接写到 `NX_PACKET` 数据区偏移 +2 字节处，越过 14 字节以太头刚好让 IP / ARP 首地址 4 字节对齐。ETH 中断（V307/V317 为 IRQ77，H417 为 IRQ110）经 `WCH_THREADX_IRQ` 进 `wch_eth_isr()`，由 IP 线程延后处理收发。

V307 与 V317 都按 32 KiB RAM 布局，包池容量很紧：主池每包 1536 B，V307 配 9 个包和 4 个 TX 槽，V317 配 11 个包和 8 个 TX 槽，各常驻 4 个 RX 槽，发送单个连续包直接在预留区填以太头零拷贝提交，遇到多段包链才另取一包合并。TCP 窗口按字节计，连续短包可能在窗口用完前吃干包池，导致对端 ACK 进不来；示例把主池低水位设成了 `2`，紧张时 TCP 会通告零窗口，另挂 4 个 80 B 辅助控制包专门给 TCP 控制报文和 ARP 用。

V317 与 H417 的百兆模式均开启 IPv4 延后线程直递（`_nx_ip_packet_receive()`）与 TCP/UDP 硬件接收校验（按 RFC 768 兼容零校验和的未分片 UDP），发送校验和交给 NetX 计算。此外两类芯片存在三处硬件差异：

- **发送对齐与缓冲**。V307/V317 支持 2 字节对齐的发送缓冲区。H417 ETH TX DMA 忽略 `Buffer1Addr` 低 2 位，因此开启 `WCH_ETH_TX_ALIGN_4=1`，用 64 个独立发送槽吸收突发流量。UDP 和控制包复制后即可归还原包，TCP 数据包的回收规则见[包和 DMA](../ports/netxduo/eth/README.md#包和-dma)。H417 关闭发送存储转发，启用第二帧操作。
- **接收尾余量**。H417 RX DMA 结束时可能写至下一个 32 字节边界。设置 `WCH_ETH_RX_BYTES=1524u`、`WCH_ETH_RX_TAIL_PAD=32u` 与 `WCH_NETX_PAYLOAD=1568u`，用编译期静态断言防止覆写相邻 `NX_PACKET` 头。主池有 64 包，16 个接收槽常驻，TCP 窗口为 36 × 1460 字节，UDP 队列深度为 32，ARP 表有 8 项。
- **空闲 `wfi` 行为**：实板测到 V307 片内 PHY 在 CPU 空闲执行 `wfi` 时会丢收包进度，因此单核网络示例固定定义 `TX_NO_WFI`；H417 在默认 SysTick0/SysTick1 与 `wfi` 空闲下 DMA 和中断唤醒均稳定工作，无需 `TX_NO_WFI`。

### H417 单向直连吞吐

若大多数轮次已接近线速，偶尔停顿数秒并伴随重传，先核对发送板接收 ACK 的路径。检查 ETH 的 RBU、`stats.rx_gaps` 和 `DMACHRDR` 是否越出接收表。使用 V5F 时，从 ELF 或 map 确认 `rx`、`tx`、`tx_bounce` 与接收主包池都位于[系统 SRAM 的 DMA 区](../cmake/dual/README.md#v5f-的-netx-以太网内存)。排查时保留原始计数，详见[接收游标恢复](../ports/netxduo/eth/README.md#h417-接收游标恢复)。

回显的反向数据可以携带 TCP 确认。单向传输常在连接开始时等 ACK，尤其当初始拥塞窗口小于接收窗口的一半时。默认配置下，NetX Duo 会在接收线程释放足够的窗口空间后主动更新窗口，否则可能等到延迟确认定时器到期。排查时可同时观察前几次 ACK 的时间、通告窗口和重传次数。

对两端都能配置的低时延直连，单独创建收发大块数据的 TCP 套接字时，可将 `nx_tcp_socket_create()` 的 `window_size` 设为 `6u * 1460u`（IPv4、MTU 1500、MSS 1460）。应用应及时取包并释放。这样约三段即可触发半窗更新。该值只控制本端接收，两个方向都需要在相应接收端设置。回显连接仍用原有的 36 段窗口。往返时延较长或中断聚合较强的链路应按带宽和时延重新选窗。

连续发送 UDP 时，包池可用数不能表示 DMA 的发送余量。可用 [H417 发送槽查询](../ports/netxduo/eth/README.md#h417-连续发送-udp)控制生产速度，并在对端核对序号。

## 适配效果

以下数据来自实板网线直连 Windows 电脑有线口（自动协商），使用 WCH GCC 12.2.0、Release `-O3`。V307 和 V317 用 `rv32imac/ilp32`、96 MHz HCLK、32 KiB RAM。速率按单向有效载荷计算（收发只计一次），主机逐字节核对。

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

短包突发虽然不再提前断连，仍会触发零窗口和重传，8 KiB 分块写入在 10.5～13.3 Mbps 之间波动，不能拿 92.8 Mbps 的大流速率代表小块收发。

**CH32H417QEU6 双核 AMP** 使用 V3F 维持心跳，V5F 运行 NetX Duo。片内 PHY 协商 100 Mbps 全双工，`rv32imafc/ilp32f`，100 MHz HCLK，默认 SysTick 与 `wfi` 空闲。64 个发送槽配置下，单连接 TCP 回显中位数为 **93.90 Mbps**（64 MiB × 3），UDP 回显中位数为 **94.78 Mbps**（1472 B，64 包在途，10 万包 × 3）。三轮 TCP 均未重传，三轮 UDP 均无丢包、重复或乱序。MTU 1500 时，计入帧头、FCS、前导码和帧间隙，TCP 和 UDP 的单向有效载荷上限分别约为 94.93 和 95.71 Mbps。

复测时把主机套接字绑定到直连网卡的 IPv4 地址。先确认一次 Ping 或单包回显成功，等主机完成 ARP 解析再发 UDP 突发流量。TCP 用两个线程同时发送和接收，主机收发缓冲各 1 MiB，每次写 4 MiB。小块写入或逐包等待回显会明显降低吞吐。

下表保留早期固件的 512 KiB 短流测试，三种模式均已烧录回读校验并完成直连回归，覆盖 ICMP（64 B / 1472 B）、UDP 5007（1～1472 B、200×64 B 突发与 RFC 768 零校验和）及 TCP 5007（多连接、100×32 B 流水线短段与 512 KiB 全双工逐字节核对）。测试长度和主机写入方式与上面的长流测试不同。

| 运行模式（镜像） | 实测轮次 | TCP 512 KiB 全双工峰值（单向 / 双向） | 状态与栈水位 |
| --- | --- | --- | --- |
| V3F 单核（`v3f.bin`，100 MHz） | 20/20 通过 | **41.66 / 83.32 Mbps** | `wch_fault=0`、`err=0`、`exh=0`、`bus_err=0` |
| V5F 单核（`v5f_pair.bin`，400 MHz） | 20/20（8 槽）+ 10/10（12 槽）通过 | **61.70 / 123.39 Mbps** | `wch_fault=0`、`bus_err=0`；栈 `app 800/2048`、`ip 1232/3072`、`tcp 864/2048`、`irq 64/4096` |
| 双核 AMP（`amp_pair.bin`，V3F 心跳 + V5F NetX） | 10/10 + 3/3 复测通过 | **60.90 / 121.80 Mbps** | 两核 `wch_fault=0`，127.5 s 内双核共享区握手同步推进；V5F 驱动统计 0 错 0 耗尽；栈 `app 832/2048`、`ip 1232/3072`、`tcp 864/2048`、`irq 64/4096` |

目前三块板都只测了单根网线直连电脑，还没测接交换机多机、人工物理拔插网线和长时间老化；V307 的连续短段压测也没补，多段包链合并分支在常规回显中未触发。

## 如何移植代码到自己的项目中

### 1. 先在本仓库跑通直连回显

把板子内置 PHY 网口直连电脑有线网卡（V307/V317 为 8 MHz 晶振，H417 为 25 MHz 晶振）。网卡保持自动获取，没有 DHCP 时 Windows 会自动分一个 `169.254.x.x/16` 地址：

```powershell
# CH32V307VCT6（IP 169.254.30.7）
python tools/fetch.py --target ch32v307vct6 --netx
cmake --preset single-netx
cmake --build --preset single-netx

# CH32V317WCU6（IP 169.254.31.7）
python tools/fetch.py --target ch32v317wcu6 --netx
cmake --preset single-netx-v317
cmake --build --preset single-netx-v317

# CH32H417QEU6（IP 169.254.41.7，生成 v3f.bin / v5f_pair.bin / amp_pair.bin）
python tools/fetch.py --target ch32h417qeu6 --netx
cmake --preset dual-netx
cmake --build --preset dual-netx
```

按板型烧录 `single.bin` 或 H417 的对应镜像后，先 `ping -4 <板卡IP>`，再往 UDP 或 TCP 5007 端口发字节就会原样回显。导出 MRS3 工程运行 `python tools/mrs.py build/examples/<预设名>`。

### 2. 手动搬进你自己的工程

前提是工程里已经跑通 [ThreadX](threadx.md)（V307/V317 为 8 MHz HSE / 96 MHz HCLK，H417 为 25 MHz HSE / 100 MHz HCLK）。

#### 第一步：准备文件

- NetX Duo 官方源码（`v6.5.2.202603b_rel`）：头文件路径加 `common/inc` 和 `ports/cortex_m3/gnu/inc`（把里面的 `nx_port.h` 放到工程头文件路径即可），源文件编入 `common/src/*.c`，配合 `-ffunction-sections -fdata-sections -Wl,--gc-sections` 裁掉未用到的协议。
- 本仓库网络驱动：共用 `ports/netxduo/eth/netx_driver.c` 和 `ports/netxduo/eth/netx_driver.h`。
  - V307 / V317：编入 `soc/single/ch32v30x/ethernet.h`、`ethernet_common.c` 与对应板级 `boards/single/ch32v307/ethernet.c` 或 `ch32v317/ethernet.c`，外设库编入 `ch32v30x_eth.c`、`ch32v30x_rcc.c`（V307 另加 `ch32v30x_dbgmcu.c`，V317 另加 `ch32v30x_gpio.c`）。V317 里的 `wait_us()` 按 96 MHz 计算，主频不同记得改。
  - H417：编入 `soc/dual/ethernet.h`、`soc/dual/ethernet.c`、`boards/dual/ethernet.c` 及外设库 `ch32h417_eth.c`、`ch32h417_gpio.c`、`ch32h417_rcc.c`；V3F 引导阶段（唤醒 V5F 前）须先启动 ETH PLL、使能 `ETH` 与 `GPIOF` 时钟并用 `NVIC_SetAllocateIRQ(ETH_IRQn, ...)` 固定中断归属核（见 [boards/dual/boot.c](../boards/dual/boot.c) 的 `route_eth()`）。

#### 第二步：统一配置编译宏

下面这些宏会影响 NetX 控制块结构体或包池布局，协议栈、驱动和应用三处必须完全一致，少配一个就会运行时跑飞：

- 所有目标共用：`NX_DISABLE_IPV6`、`NX_DRIVER_DEFERRED_PROCESSING`、`NX_ENABLE_LOW_WATERMARK`、`NX_ENABLE_DUAL_PACKET_POOL`、`NX_IP_PERIODIC_RATE=TX_TIMER_TICKS_PER_SECOND`
- V307 与 V317 额外增加：`TX_NO_WFI`（关掉空闲 `wfi`，防止 V307/V317 内置 PHY 停收）；V317 再加 `WCH_NETX_V317`、`NX_TCP_MAXIMUM_TX_QUEUE=4`、`NX_ENABLE_INTERFACE_CAPABILITY`
- H417 额外定义 `WCH_NETX_PAYLOAD=1568u`、`NX_TCP_MAXIMUM_TX_QUEUE=36`、`NX_TCP_MAXIMUM_RX_QUEUE=40`、`NX_ENABLE_INTERFACE_CAPABILITY`（无需 `TX_NO_WFI`）

#### 第三步：绑定 ETH 中断

在大写 `.S` 汇编文件里接管 ETH 中断（V307/V317 为 IRQ77，H417 为 IRQ110），不要写带 `interrupt` 属性的 `ETH_IRQHandler`：

```asm
#include "wch_irq.h"
    WCH_THREADX_IRQ ETH_IRQHandler, wch_eth_isr
```

#### 第四步：按顺序初始化并轮询 PHY

初始化顺序照 [examples/netx_echo.h](../examples/netx_echo.h)（被 [examples/single/netx.c](../examples/single/netx.c) 与 [examples/dual/netx.c](../examples/dual/netx.c) 共用）来：

1. 在 `tx_application_define()` 中先调 `nx_system_initialize()`，创建网络线程。
2. 在网络线程里建主包池（每包载荷用 `WCH_NETX_PAYLOAD`，V307/V317 为 1536 B，H417 为 1568 B，缓冲 `_Alignas(16)`），紧接着调 `nx_packet_pool_low_watermark_set(&pool, 2)`。再建辅助控制包池（V307/V317 为 4 × 80 B，H417 为 8 × 80 B）。
3. 调 `nx_ip_create(&ip, "net", IP地址, 子网掩码, &pool, wch_netx_driver, ip_stack, sizeof(ip_stack), 3)`，随后调 `nx_ip_auxiliary_packet_pool_set(&ip, &control_pool)`，再按需启用 ARP、ICMP、UDP、TCP。
4. 在应用线程里每隔约 10 ms 调用一次链路维护命令：

```c
ULONG link;
nx_ip_driver_direct_command(&ip, WCH_NETX_POLL, &link);
```

PHY 协商、极性校正和断线重连都在这个命令里借 NetX 内部锁串行执行，不要在中断或其他线程里直接读写 PHY 寄存器。

#### 第五步：适配自己板子时的注意点

V307 和 V317 都会占用 `PLL3` 和 `PREDIV2`。V317 片内 RMII 固定占了 `PD8(MDIO)`、`PE15(MDC)`、`PE8(TXEN)`、`PE10/PE11(TXD1/0)`、`PE12(REFCLK)`、`PE9(CRSDV)`、`PE13/PE14(RXD1/0)`，H417 片内 PHY 指示灯使用 `PF0(Link)` 和 `PF2(ACT)`（AF10）并占用 ETH PLL，应用不要复用这些引脚。

接入局域网或交换机时，把 `169.254.x.x/16` 换成自己的 IP、子网掩码和默认网关，并按局域网设备数调大 ARP 缓存（示例只留了 3 项）。部分开发板出厂 MAC 区为全 `FF`，`ethernet_common.c` 会退回固定本地地址，多块板子接同一交换机前要分别配不同的单播 MAC。

如果板子外接独立 PHY（如 DP83848 / LAN8720），`ports/netxduo/eth/netx_driver.c` 可以直接复用，只需按外置 PHY 重写板级 `wch_eth_init()`、`wch_eth_link()`、`wch_eth_stop()` 和引脚初始化。若换到带数据缓存的芯片，还要在 `netx_driver.c` 的 DMA 交接处补缓存清理与失效操作。

另外，用 WCH-LinkE 中途重连运行中的 V317 时，OpenOCD 可能关掉 HSE 导致 PLL3 无法锁定、网口无法重新协商。可查 `RCC->CTLR` 的 `HSERDY` 和 `PLL3RDY`，调试时尽量在同一会话内执行 `reset halt` 后再 `resume`，避免反复重连。
