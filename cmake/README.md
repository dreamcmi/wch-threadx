<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 构建入口和各系列的分工。 -->

# 构建文件怎么找

[根目录入口](../CMakeLists.txt) 负责按顺序加载下面的文件。

| 文件 | 做什么 |
| --- | --- |
| [target.cmake](target.cmake) | 在启用工具链前确认板型，拒绝复用其他板的缓存，生成 `wch-target.json` |
| [wch.cmake](wch.cmake) | 根据清单的主版本找 WCH GCC、objcopy 和 size |
| [dependencies.cmake](dependencies.cmake) | 选取原厂包和各层源码路径，生成 `firmware_versions.h`，核对 GCC 版本 |
| [ports/](ports/README.md) | 按系列配置给出的 ABI 选择上下文实现，给出内核需要的汇编文件 |
| [threadx.cmake](threadx.cmake) | 构建公共 ThreadX 库，配置可选的 [TraceX 追踪](../docs/tracex.md)，登记镜像与内核库，按引导程序或具体示例设置 `WCH_IMAGE_ROLE`，供[板级入口](../boards/image_id.h)标记固件用途 |
| [netx.cmake](netx.cmake) | NetX Duo、独立及集成模式 Crypto、NetX Secure 的静态库和端口头校验，生成青稞 `nx_port.h` 和 [TLS 接收副本](../docs/netxduo.md#tls-连接关闭) |
| [netx-addons.cmake](netx-addons.cmake) | 选择 IPv4 Addons 源文件和头路径，按需链接 FileX，为状态页生成[只读 HTTP 回调](../docs/netxduo.md#只读-http-回调)所需的服务端副本 |
| [usbx.cmake](usbx.cmake) | 为 V317 和 H417 共用的[回显示例](../examples/usbx/echo.c)装配 USBX 设备栈、Generic 端口与可选的 CDC ACM 类 |
| [dual/](dual/README.md) | 处理双核 H4 的时基、启动、链接脚本、引导、AMP、NetX Duo 与 USBFS 装配 |
| [single/](single/README.md) | 从单核清单取料号参数，检查选项，准备原厂文件副本并构建单一镜像 |

默认查找 MounRiver Studio 3 自带的工具链。H417 使用 GCC 12，其他安装位置可设置 `WCH_GCC_BIN`，指向包含 `riscv-wch-elf-gcc.exe` 的目录。

板型清单的 `series` 决定从 `single/` 还是 `dual/` 加载各层代码。`dual-release`、`dual-debug`、`dual-user`、`dual-netx` 默认选择 CH32H417QEU6，`h417-*` 兼容预设继承对应配置，构建目录沿用各自的预设名。

单核与双核的示例预设见 [CMakePresets.json](../CMakePresets.json)。新板需要提供哪些文件见[新增目标](../docs/add-target.md)。

## 选择 NetX Duo Addons

[netx-addons.cmake](netx-addons.cmake) 按 `WCH_NETX_ADDONS` 把官方 IPv4 组件编入 `netxduo` 静态库。以分号分隔名称，在 PowerShell 中给整个参数加引号。默认列表为空，`dual-netx-addons` 始终包含 `web;mqtt;dns;sntp`，同一配置传入的选项在此基础上追加。普通 `dual-netx`、`single-netx`、`single-netx-v317` 和 `dual-netx-secure` 也能按需选用。独立 Crypto 示例不含 IP 栈。

例如给 H417 的回显示例加入 DHCP、DNS 和 Web 客户端，单独生成一套构建目录。

```powershell
python tools/fetch.py --target ch32h417qeu6 --netx
cmake --preset dual-netx -B build/examples/dual-netx-client "-DWCH_NETX_ADDONS=dhcp;dns;web_client"
cmake --build build/examples/dual-netx-client
```

配置结果见构建目录 `wch-target.json` 中的 `netx_addons`。选中组件后，应用仍需创建对象、分配线程栈和包池、调用协议接口。上例运行的仍是回显程序。

要让 mDNS、TLS 和 Crypto 在 H417 的 V5F 上共同运行，可使用 [`dual-netx-secure-mdns`](../examples/dual/README.md#同时运行-mdnstls-和-crypto)。该预设用 `WCH_NETX_TLS_MDNS=ON` 加入 mDNS 并定义 `NX_MDNS_DISABLE_CLIENT`、`NX_SECURE_TLS_CLIENT_DISABLED`。要开发 HTTPS 或 MQTT 等 TLS 客户端，请从 `dual-netx-secure` 选择所需组件。

| 组件名 | 包含的功能和依赖 |
| --- | --- |
| `auto_ip`、`dhcp`、`dns`、`sntp`、`snmp` | IPv4 自动地址、DHCP 客户端和服务端、DNS 和 SNTP 客户端、SNMP 代理 |
| `web`、`http`、`ftp`、`tftp` | 每项包含客户端和服务端。`web` 提供 `nx_web_http_*` 接口，`http` 提供 `nx_http_*` 接口。运行上面的依赖命令时追加 `--filex`，即使 Web 只用回调提供页面也须链接 FileX。访问磁盘时由应用初始化 FileX 并挂载介质 |
| `web_client`、`http_client`、`ftp_client`、`tftp_client` | 只编客户端，无需 FileX。与对应完整组件同时指定时合并为完整组件。选用 `dual-netx-secure` 和 `web` 或 `web_client` 可调用 HTTPS 接口 |
| `mqtt`、`websocket`、`cloud`、`smtp`、`pop3`、`telnet`、`rtp`、`rtsp` | MQTT 和 WebSocket 客户端、NetX Cloud、邮件客户端、Telnet 客户端和服务端、RTP 发送端和 RTSP 服务端 |
| `bsd` | 使用 `nx_bsd_*` 接口，避免与 newlib 类型冲突。`WCH_NETX_BSD` 通过[青稞端口](../ports/threadx/qingke/tx_port.h)给每个 `TX_THREAD` 添加 4 字节的 `bsd_errno` 字段，内核、库和应用须一起重编 |
| `mdns`、`ptp` | mDNS 和默认 UDP 模式的 PTP 客户端需要 IPv4 组播。两者都会为[以太网驱动](../ports/netxduo/eth/README.md)开启 `WCH_NETX_MULTICAST` |
| `nat`、`ppp`、`pppoe` | NAT 预留两个接口，需另接第二个驱动。PPP 需应用提供链路收发。PPPoE 的发现和会话帧按下文选择接收角色 |

`WCH_NETX_PPPOE_ROLE` 默认为 `OFF`。设为 `CLIENT` 或 `SERVER` 时自动包含 `pppoe`，为二层头预留 24 字节并启用对应的[驱动分发](../ports/netxduo/eth/README.md)。同选 `ppp` 时启用 `NX_PPP_PPPOE_ENABLE` 并预留第二个接口。[dual-netx-access](../examples/dual/netx_access.c) 展示拨号、挂接 PPP 接口和会话收发。选择 `pppoe` 的库统一把发现命令改为 53，避免与链路轮询的 51 冲突。

`all` 编译表中的全部组件，需 `--filex`。各组件的运行条件仍需逐项满足。H417 的双栈客户端单独开启 IPv6，[dual-netx-v6](../examples/dual/netx_v6.c) 选入 DHCPv6、IGMP 和 MLD。Azure IoT 另需依赖清单之外的 `azure-sdk-for-c`，选择 `azure_iot` 会在配置阶段报错。

H417 的 RTSP 构建校验上游摘要后生成端口解析副本，详见[协议适配](../docs/netxduo.md#直连应用的协议边界)。
