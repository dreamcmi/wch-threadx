<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief Eclipse NetX Duo 全系列教学与实战示例总索引。 -->

# NetX Duo 示例索引（`examples/NetX/`）

本目录提供 **38 个独立的 NetX Duo、NetX Secure 和 NetX Crypto 示例**，统一入口为 `UINT example_init(void)`。需要外部主机的示例先按各自 README 准备对端服务。

## 实板验证范围

[2026-12-29 的 H417 功能短测](../README.md#实板验证范围)中，38 个示例均至少一次达到预期，修复后集中复测了其中 17 项。CH32H417QEU6 使用 `v5f_pair.bin`，由 V3F 引导 V5F 单核运行。网络交互使用片上 ETH，通过网线直连 NUCLEO-H563ZI。独立加密、字节序和包池生命周期在 H417 板内自检。其他核配置、单核芯片和 RAM 虚拟网卡需分别验证。

- 直连时板端通常为 `192.168.41.7/24`，对端通常为 `192.168.41.8/24`。DHCP、DNS、SNTP 等服务由测试对端提供或访问，地址按示例调整。DHCP 只验证获取租约，SNTP 只验证首次同步和本地时间推进。mDNS 在缓存中发现了对端服务，单次同步查询只返回了本机服务。
- 已核对 TCP 分段回显、HTTP 传输中断后的重试和 MQTT 确认超时后的重连。MQTT 遗嘱检查仅涉及连接报文中的内容和标志，未验证代理向第三方转发。TLS 使用本地测试凭据。
- [链路恢复](IP/LinkStatusRecovery/README.md) 由对端软件控制 PHY 断链和恢复，未物理拔插网线。[吞吐示例](Performance/ThroughputBench/README.md) 分别短时检查了 TCP 和 UDP 回显，未测试持续满载。

## 公共辅助层（`common/`）

| 文件 | 用途 |
| --- | --- |
| [nx_example_common.h](common/nx_example_common.h) / [nx_example_common.c](common/nx_example_common.c) | 双驱动统一封装（`nx_example_driver_entry`、`NX_EXAMPLE_DMA`、`nx_example_link_poll()`、`nx_example_wait_link_up()`、`nx_example_configure_dual_pool()`）、IPv4/MAC 格式化与状态码文本转换 |
| [nx_example_mqtt.h](common/nx_example_mqtt.h) | 明文 MQTT 示例共用的 SUBACK / PUBACK 报文编号匹配、接收队列处理与超限消息丢弃 |
| [nx_example_certs.h](common/nx_example_certs.h) | TLS/HTTPS/MQTTS 专用本地测试 CA、P-256 服务端 X.509 证书与私钥，以及紧凑 P-256 + AES-128-GCM 加密套件表 |

> [!WARNING]
> [nx_example_certs.h](common/nx_example_certs.h) 中内嵌的测试 CA、叶证书与 EC 私钥**仅限本地开发测试，严禁用于生产环境**。生产固件必须使用独立签发、受硬件/受控产线保护的唯一设备凭据。

## ETH 硬件驱动与 RAM 虚拟驱动切换

IP 栈示例通过 `-DWCH_NETX_DRIVER` 选择驱动。RAM 虚拟网卡仅在本机传递报文，不会接入网线上的对端。可用它练习本地初始化或运行带环回逻辑的示例。需要外部服务器或客户端的示例仍需相应的对端。

| 选项 | 说明 | 适用目标 |
| --- | --- | --- |
| `-DWCH_NETX_DRIVER=auto`（默认） | 在支持的 ETH 目标上选择片上网卡，其余目标选择 RAM 驱动 | 仍须满足所选示例的 Flash 和 RAM 需求 |
| `-DWCH_NETX_DRIVER=ETH` | 使用 WCH ETH 硬件驱动、双包池与低水位保护 | 仅 `ch32v307vct6`、`ch32v317wcu6`、`ch32h417qeu6` 的纯 M 态 |
| `-DWCH_NETX_DRIVER=RAM` | 使用官方 `_nx_ram_network_driver` 虚拟以太网驱动 | 例如 `single-netx-ram` 选择 CH32V307RCT6 和 [InitStaticIPv4](IP/InitStaticIPv4/README.md) |

> [!NOTE]
> `NetX/Crypto/Standalone` 启用 `NX_CRYPTO_STANDALONE_ENABLE`，不依赖网卡、IP 协议栈或 `nx_system_initialize()`。在 H417 上，使用 TLS、Addons 或 IPv6 的示例仅在 V5F 上运行。若使用 `amp_pair.bin`，V3F 运行 AMP 配套程序。

## NetX Duo 数据包所有权黄金法则

编写或修改 NetX Duo 应用时，必须严格遵守以下所有权约定（本目录全部示例均以此为准）：

1. **发送成功转移所有权**：调用 `nx_tcp_socket_send()`、`nx_udp_socket_send()`、`nx_secure_tls_session_send()`、`nx_web_http_client_request_packet_send()`、`nx_ftp_client_file_write()`、`nx_tftp_client_file_write()` 等发送接口返回 `NX_SUCCESS` 后，数据包已归协议栈管理，调用者**绝不可**再读取或释放。
2. **发送失败归调用者释放（注意 TFTP 例外）**：上述发送接口（或发送前的 `nx_packet_data_append()`）返回非 `NX_SUCCESS` 时，数据包通常仍归调用者所有，**必须**调用 `nx_packet_release()`，否则将导致包池永久泄漏。例外：`nx_tftp_client_file_write()` 在通过状态检查后即接管数据包，UDP 发送失败会在其内部自动释放该包，发送成功但等待 ACK 返回 `NX_TFTP_TIMEOUT` 时包也已交由协议栈处理，仅在返回 `NX_TFTP_NOT_OPEN` / `NX_PTR_ERROR` 时需调用者释放。
3. **接收包用完必释**：通过 `nx_tcp_socket_receive()`、`nx_udp_socket_receive()`、`nx_icmp_ping()`、`nx_web_http_client_response_body_get()` 等收到的任何非空 `NX_PACKET *`（即使伴随 `NX_WEB_HTTP_GET_DONE` 或 `NX_TFTP_END_OF_FILE`），处理完后**必须**调用 `nx_packet_release()`（除非将其原样零拷贝转发给发送接口且发送成功）。
4. **严禁双重释放**：释放链式数据包只需对头包调用一次 `nx_packet_release()`，严禁对同一指针或子包重复释放。

## 全部 38 个示例目录

### 基础 IP、数据包池、ARP 与 ICMP

| # | 示例路径 | 说明 |
| --- | --- | --- |
| 1 | [IP/InitStaticIPv4](IP/InitStaticIPv4/README.md) | 协议栈初始化、IP 实例创建与静态 IPv4 地址/掩码/网关配置 |
| 2 | [IP/LinkStatusRecovery](IP/LinkStatusRecovery/README.md) | 链路状态回调、断线感知与重连后免费 ARP 恢复 |
| 3 | [IP/ByteOrder](IP/ByteOrder/README.md) | 主机/网络字节序转换（`NX_CHANGE_ULONG_ENDIAN` / `IP_ADDRESS`） |
| 4 | [PacketPool/Lifecycle](PacketPool/Lifecycle/README.md) | Packet Pool 申请、多包链式追加、提取、拷贝、空池检测与归还校验 |
| 5 | [ARP/DynamicQuery](ARP/DynamicQuery/README.md) | ARP 静态表项、动态设置、IP/MAC 双向查找与免费 ARP |
| 6 | [ICMP/Ping](ICMP/Ping/README.md) | ICMP 启用、Ping 发送、应答载荷核对与 RTT 统计 |

### TCP 传输层

| # | 示例路径 | 说明 |
| --- | --- | --- |
| 7 | [TCP/Client](TCP/Client/README.md) | TCP Client 绑定、连接、收发与优雅断开 |
| 8 | [TCP/Server](TCP/Server/README.md) | TCP Server 监听、接受、零拷贝回显与 `unaccept`/`relisten` 循环 |
| 9 | [TCP/MultiConnection](TCP/MultiConnection/README.md) | 多 `NX_TCP_SOCKET` 共享端口的事件驱动并发监听与服务 |
| 10 | [TCP/SegmentedReceive](TCP/SegmentedReceive/README.md) | TCP 流式字节按帧头魔数/长度重组（处理粘包与半包） |
| 11 | [TCP/AutoReconnect](TCP/AutoReconnect/README.md) | TCP 断线回调检测、套接字清理与指数退避自动重连 |

### UDP 传输层

| # | 示例路径 | 说明 |
| --- | --- | --- |
| 12 | [UDP/Client](UDP/Client/README.md) | UDP Client 动态端口绑定、发包与超时接收应答 |
| 13 | [UDP/Server](UDP/Server/README.md) | UDP Server 绑定、提取对端地址/端口并零拷贝回显 |
| 14 | [UDP/Broadcast](UDP/Broadcast/README.md) | UDP 受限广播（`255.255.255.255`）与子网广播收发 |
| 15 | [UDP/Multicast](UDP/Multicast/README.md) | UDP IGMP 组播加入、回环/局域网组播收发与退出 |

### 网络配置与服务发现（DHCP / DNS / mDNS）

| # | 示例路径 | 说明 |
| --- | --- | --- |
| 16 | [DHCP/Client](DHCP/Client/README.md) | DHCP Client 动态获取 IPv4、掩码、默认网关与 DNS |
| 17 | [DHCP/Server](DHCP/Server/README.md) | DHCP Server 地址池配置、网络参数下发与租约统计 |
| 18 | [DNS/Resolve](DNS/Resolve/README.md) | DNS Client 服务器配置与 IPv4 A 记录域名解析 |
| 19 | [mDNS/ServiceDiscovery](mDNS/ServiceDiscovery/README.md) | mDNS 本地主机名/服务注册发布与局域网零配置发现 |

### MQTT 物联网通信

| # | 示例路径 | 说明 |
| --- | --- | --- |
| 20 | [MQTT/BasicPubSub](MQTT/BasicPubSub/README.md) | MQTT 基础连接、订阅、周期发布与事件回调读取 |
| 21 | [MQTT/QosWillRetain](MQTT/QosWillRetain/README.md) | MQTT QoS0/QoS1 发布、遗嘱消息（LWT）与保留消息 |
| 22 | [MQTT/AutoReconnect](MQTT/AutoReconnect/README.md) | MQTT 心跳保活、断线回调、指数退避重连与自动重订 |
| 23 | [MQTT/TlsClient](MQTT/TlsClient/README.md) | MQTT over TLS 1.2（P-256 X.509 校验，8883 端口） |

### HTTP / HTTPS Web 通信

| # | 示例路径 | 说明 |
| --- | --- | --- |
| 24 | [HTTP/GetPost](HTTP/GetPost/README.md) | HTTP/1.1 GET 与带 JSON 正文的 POST 请求 |
| 25 | [HTTP/FileDownload](HTTP/FileDownload/README.md) | HTTP 分块流式下载大资源并计算增量 FNV-1a 校验 |
| 26 | [HTTP/Server](HTTP/Server/README.md) | NetX Web HTTP Server（FileX RAM Disk + 动态回调） |
| 27 | [HTTPS/Client](HTTPS/Client/README.md) | HTTPS Client 加密 GET 请求与测试 CA 校验 |
| 28 | [HTTPS/Server](HTTPS/Server/README.md) | HTTPS Server（TLS 1.2 P-256 服务端证书 + FileX RAM Disk） |

### NetX Secure TLS 安全与证书校验

| # | 示例路径 | 说明 |
| --- | --- | --- |
| 29 | [TLS/SessionManagement](TLS/SessionManagement/README.md) | TLS 会话元数据核算、握手、加密回显与 `close_notify` 结束 |
| 30 | [TLS/CertificateVerify](TLS/CertificateVerify/README.md) | X.509 本地证书解析、根 CA 信任库注册与主机名/EKU 验证回调 |

### 时间同步与文件传输（SNTP / FTP / TFTP）

| # | 示例路径 | 说明 |
| --- | --- | --- |
| 31 | [SNTP/TimeSync](SNTP/TimeSync/README.md) | SNTP 单播时间同步、状态检测与 Unix UTC 秒/微秒获取 |
| 32 | [FTP/Client](FTP/Client/README.md) | FTP Client 被动模式列目录、上传与回读文件 |
| 33 | [FTP/Server](FTP/Server/README.md) | FTP Server 自定义登录回调并对接 FileX RAM Disk |
| 34 | [TFTP/Client](TFTP/Client/README.md) | TFTP Client 512 字节分块上传与下载 |
| 35 | [TFTP/Server](TFTP/Server/README.md) | TFTP Server（UDP 69）对接 FileX RAM Disk |

### IPv6、独立加密与吞吐性能基准

| # | 示例路径 | 说明 |
| --- | --- | --- |
| 36 | [IPv6/AddressPing](IPv6/AddressPing/README.md) | IPv6 链路本地与静态全局地址配置、NDP 查询与 ICMPv6 Ping |
| 37 | [Crypto/Standalone](Crypto/Standalone/README.md) | 独立 NetX Crypto（SHA-256、HMAC-SHA-256、AES-128-GCM，无需 IP 栈） |
| 38 | [Performance/ThroughputBench](Performance/ThroughputBench/README.md) | V307/V317/H417 高速 TCP/UDP 直连回显吞吐基准（别名 `netx`） |
