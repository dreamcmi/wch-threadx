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
| [examples.cmake](examples.cmake) | 解析六大组件示例路径（`-DWCH_EXAMPLE=<Component>/<Category>/<Name>`）与兼容别名，自动推断所需中间件、配置宏及公共/平台源码 |
| [threadx.cmake](threadx.cmake) | 构建公共 ThreadX 库，配置性能信息宏与可选的 [TraceX 追踪](../docs/tracex.md)，登记镜像与内核库 |
| [netx.cmake](netx.cmake) | NetX Duo、独立及集成模式 Crypto、NetX Secure 的静态库和端口头校验，生成青稞 `nx_port.h` 和 [TLS 接收副本](../docs/netxduo.md#tls-连接关闭) |
| [netx-addons.cmake](netx-addons.cmake) | 按所选 NetX 示例及 `WCH_NETX_ADDONS` 装配官方 Addons（DHCP/DNS/mDNS/MQTT/Web/SNTP/FTP/TFTP 等），按需链接 FileX |
| [usbx.cmake](usbx.cmake) | 按[控制器 IP](../ports/usbx/README.md)选择驱动，按所选 [USBX 示例](../examples/USBX/README.md)动态装配 USBX 设备栈、Generic 端口与对应设备类（CDC ACM / HID / MSC / Audio / Video / DFU / WinUSB / 复合设备） |
| [dual/](dual/README.md) | 处理双核 H4 的时基、启动、链接脚本、引导、AMP、NetX Duo 与 USBFS 装配 |
| [single/](single/README.md) | 从单核清单取料号参数，检查选项，准备原厂文件副本并构建单一镜像 |

默认查找 MounRiver Studio 3 自带的工具链。H417 使用 GCC 12，其他安装位置可设置 `WCH_GCC_BIN`，指向包含 `riscv-wch-elf-gcc.exe` 的目录。

板型清单中的 `series` 决定构建脚本用 [single/](single/README.md) 还是 [dual/](dual/README.md)。板级代码和工具也按核数分组。[芯片层](../soc/README.md)按芯片系列组织，共用代码放在 [soc/common/](../soc/common/README.md)。各组件的配置头集中在 [configs/](../configs/README.md)。

`dual-release`、`dual-debug`、`dual-user`、`dual-netx` 默认选择 CH32H417QEU6，`h417-*` 兼容预设继承对应配置，构建目录沿用各自的预设名。

单核与双核的示例预设见 [CMakePresets.json](../CMakePresets.json)。新板需要提供哪些文件见[新增目标](../docs/add-target.md)。

## 选择 NetX Duo 示例与 Addons

[examples.cmake](examples.cmake) 根据所选 `NetX/<分类>/<名称>` 示例自动启用所需的 Addons、TLS、IPv6 或组播宏（详见 [examples/NetX/README.md](../examples/NetX/README.md)），同时保留 `WCH_NETX_ADDONS`（以分号分隔）用于自定义追加组件。旧版聚合示例已拆分，迁移时请直接选择协议示例。以下命令构建 H417 HTTP 服务端。

```powershell
python tools/fetch.py --target ch32h417qeu6 --netx --filex
cmake --preset dual-netx-http
cmake --build --preset dual-netx-http
```

配置结果见构建目录 `wch-target.json` 中的 `example`、`netx_driver` 与 `netx_addons`。选中组件后，应用只需关注自身业务逻辑，公共初始化和双驱动切换由 [examples/NetX/common/](../examples/NetX/common/nx_example_common.h) 统一提供。

| 组件名 | 包含的功能和依赖 |
| --- | --- |
| `auto_ip`、`dhcp`、`dns`、`sntp`、`snmp` | IPv4 自动地址、DHCP 客户端和服务端、DNS 和 SNTP 客户端、SNMP 代理 |
| `web`、`http`、`ftp`、`tftp` | 每项包含客户端和服务端。`web` 提供 `nx_web_http_*` 接口，`http` 提供 `nx_http_*` 接口。运行上面的依赖命令时追加 `--filex`，即使 Web 只用回调提供页面也须链接 FileX。访问磁盘时由应用初始化 FileX 并挂载介质 |
| `web_client`、`http_client`、`ftp_client`、`tftp_client` | 只编客户端，无需 FileX。与对应完整组件同时指定时合并为完整组件。`dual-netx-https` 使用 `web` 和 TLS，`NetX/HTTPS/Client` 使用 `web_client` 和 TLS |
| `mqtt`、`websocket`、`cloud`、`smtp`、`pop3`、`telnet`、`rtp`、`rtsp` | MQTT 和 WebSocket 客户端、NetX Cloud、邮件客户端、Telnet 客户端和服务端、RTP 发送端和 RTSP 服务端 |
| `bsd` | 使用 `nx_bsd_*` 接口，避免与 newlib 类型冲突。还须统一定义 `WCH_NETX_BSD`，通过[青稞端口](../ports/threadx/qingke/tx_port.h)给每个 `TX_THREAD` 添加 4 字节的 `bsd_errno` 字段，内核、库和应用须一起重编 |
| `mdns`、`ptp` | mDNS 和默认 UDP 模式的 PTP 客户端需要 IPv4 组播。mDNS 示例会自动启用 `WCH_NETX_MULTICAST`。如果只追加 Addon，须另行核对[以太网驱动](../ports/netxduo/eth/README.md)的组播配置 |
| `nat`、`ppp`、`pppoe` | NAT 需另接第二个驱动。PPP 需应用提供链路收发。PPPoE 的发现和会话帧需另配[以太网驱动的接收角色](../ports/netxduo/eth/README.md#pppoe-帧收发) |

以上组件均由 [netx-addons.cmake](netx-addons.cmake) 按需编入 `netxduo` 静态库，不混入上游示例源码。
