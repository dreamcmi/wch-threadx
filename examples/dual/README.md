<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief H4 双核分场景极简示例说明、串口输出与 M/U 切换方法。 -->

# H4 双核示例（`examples/dual/`）

板级 `main()` 在 [boot.c](../../boards/dual/boot.c) 中配好时钟和串口后调用 `tx_kernel_enter()`。内核初始化节拍并进入示例的 `tx_application_define()`，每核先[注册线程栈错误通知](../README.md#共用的错误检查)，再创建应用对象。

| `-DWCH_EXAMPLE=` | 对应源文件 | 说明 |
| --- | --- | --- |
| `auto`（默认） | 纯 M：`v3f`/`v5f` 用 [basic.c](basic.c)，`amp_v3f`/`amp_v5f` 用 [amp.c](amp.c)<br>M/U：`v3f`/`v5f` 用 [user_mode.c](user_mode.c)，`amp_v3f`/`amp_v5f` 用 [user_amp.c](user_amp.c) | 一次构建即可同时跑单核与双核 AMP 最小示例 |
| `basic` | [basic.c](basic.c) | 单个线程每秒 `tx_thread_sleep` 一次并打印 `count` |
| `timer` | [timer.c](timer.c) | 周期软件定时器（1 s）发信号量唤醒工作线程并打印 `count` |
| `queue` | [queue.c](queue.c) | 发送线程每秒入队，高优先级接收线程取出并打印 `count` |
| `amp` | `amp_v3f`/`amp_v5f` 用 [amp.c](amp.c)（`v3f`/`v5f` 用 [basic.c](basic.c)） | 两核每 10 ms 调用 `amp_poll()` 推进 IPC/HSEM 握手，每秒打印 `count` 与 `peer` |
| `user_mode` | `v3f`/`v5f` 用 [user_mode.c](user_mode.c)，`amp_v3f`/`amp_v5f` 用 [user_amp.c](user_amp.c) | U 态线程经 `ecall` 发送队列消息，M 态线程接收、打印并在 AMP 中推进握手（需 `-DWCH_USER_MODE=ON`） |
| `netx` | `v3f`/`v5f`/`amp_v5f` 用 [netx.c](netx.c)（复用 [netx_echo.h](../netx_echo.h)），`amp_v3f` 用 [amp.c](amp.c) | 片内 10/100M PHY、IPv4 Ping、UDP 5007 与 TCP 5007 回显，AMP 下同步推进双核心跳（仅 `ch32h417qeu6` 纯 M 态） |
| `netx_crypto` | [netx_crypto.c](../netx_crypto.c)，AMP 的 V3F 运行 [amp.c](amp.c) | [独立运行 NetX Crypto](../README.md#独立运行-netx-crypto)，无需网线 |
| `netx_addons` | [netx_addons.c](netx_addons.c) 和 [netx_service.c](netx_service.c) | H417 V5F 提供 HTTP 状态页，运行 DNS、SNTP、MQTT 客户端 |
| `netx_secure` | [netx_secure.c](netx_secure.c) 和 [netx_service.c](netx_service.c) | H417 V5F 提供带服务器证书的 TLS 1.2 回显 |
| `dual-netx-client` | [netx_client.c](netx_client.c) 和 [netx_requests.h](netx_requests.h) | 双栈、DHCPv4、HTTP、FTP、TFTP、WebSocket、MQTT 客户端 |
| `dual-netx-tls13` | [netx_tls13.c](netx_tls13.c) 和 [netx_requests.h](netx_requests.h) | 通过 TLS 1.3 访问 HTTPS 和 MQTTS |
| `dual-netx-dtls` | [netx_dtls.c](netx_dtls.c) | DTLS 1.2 数据报回显客户端 |
| `dual-netx-v6`、`dual-netx-upload` | [netx_v6.c](netx_v6.c)、[netx_client.c](netx_client.c) | DHCPv6 和组播、IPv6 应用、FTP/TFTP 上传 |
| `dual-netx-files`、`dual-netx-dispatch` | [netx_files.c](netx_files.c)、[netx_dispatch.c](netx_dispatch.c) | DHCPv4 和文件服务、自动地址、管理与邮件 |
| `dual-netx-media`、`dual-netx-access` | [netx_media.c](netx_media.c)、[netx_access.c](netx_access.c) | PTP、RTSP 与 RTP、PPP over Ethernet |
| `dual-netx-websecure`、`dual-netx-wss` | [netx_websecure.c](netx_websecure.c)、[netx_wss.c](netx_wss.c) | HTTPS、WS 和 WSS 服务端及 WSS 客户端 |
| `dual-netx-datagrams`、`dual-netx-ssh` | [netx_datagrams.c](netx_datagrams.c)、[netx_ssh.c](netx_ssh.c) | CoAP/CoAPS 资源服务、SSH 与 SFTP 客户端 |
| `usbx` | [usbx/echo.c](../usbx/echo.c) | H417 纯 M 态 CDC ACM 或 WinUSB 回显。[P1 全速](#usbx-全速设备)用 V3F，[P2 高速](#usbx-高速设备)可选 V3F 或 V5F |

## 构建与串口输出

默认构建（`WCH_EXAMPLE=auto`）按[根目录快速上手](../../README.md#先跑起来)执行即可；切换独立示例时传 `-DWCH_EXAMPLE=timer` 或 `-DWCH_EXAMPLE=queue`（建议放进独立构建目录）：

```powershell
cmake --preset dual-release -B build/examples/dual-queue -DWCH_EXAMPLE=queue
cmake --build build/examples/dual-queue
```

默认构建会自动生成[组合镜像](../../docs/threadx.md#6-双核-h417-和排错速查)。V3F 单核用 `v3f.bin`，V5F 单核用 `v5f_pair.bin`，双核 AMP 用 `amp_pair.bin`。三种镜像都从程序区偏移 `0` 写入，写完回读比对，详见[原厂工具烧录](../../tools/README.md#用原厂工具烧录)。

烧录后接好 USART2（PA2 接串口模块 RX，115200 8N1）。输出第一列为核编号（`3` 为 V3F，`5` 为 V5F），中间为事件名，末尾为 8 位十六进制数：

```text
3 CH32H417EVT-1.81 ThreadX-v6.5.2.202603b_rel 05F5E100
3 tick SysTick 00000000
3 count 00000001
3 count 00000002
3 count 00000003
```

第一行末尾 `05F5E100` 为 100,000,000（HCLK 100 MHz）；第二行表示当前使用 `SysTick0`（切回硬件 TIM 时输出 `tick TIM 00000006`）。运行 `amp` 模式且启用 [amp.c](amp.c) / [user_amp.c](user_amp.c) 时，V3F 每秒会紧跟一行 `3 peer XXXXXXXX` 表示已确认的 V5F 握手序号（串口只由 V3F 输出，V5F 的 `wch_log` 为空操作）。默认使用 SysTick 时，请勿在应用代码中调用原厂 `Delay_Init` / `Delay_Us` / `Delay_Ms`，任务内延时请使用 `tx_thread_sleep()`。

## 体验 M/U 混合态与 PMP

在仓库根目录构建混合态示例。运行双核 AMP 时，选用 `build/examples/dual-user/amp_pair.bin`。

```powershell
cmake --preset dual-user
cmake --build --preset dual-user
```

该预设同时开启 `WCH_USER_MODE` 与 `WCH_PMP`（`dual-release` 默认关闭）：

- 单核镜像（`v3f` / `v5f`）编译 [user_mode.c](user_mode.c)：U 态线程 `count_samples` 每秒调用 `wch_u_sleep` 和 `wch_u_queue_send` 向队列发送计数，M 态线程 `print_count` 取出并从串口打印。
- 双核 AMP 镜像（`amp_v3f` / `amp_v5f`）编译 [user_amp.c](user_amp.c)。U 态线程每 10 ms 上报序号，M 态线程每次收消息推进一次 `amp_poll()`，每满 100 条输出 `count` 和 `peer`。
- 两种示例的 U 态线程都只持有 `SEND_COUNT`（下标 0）一个句柄。用户函数标记为 `WCH_USER_CODE`，`user_stack` 和 `producer_stack` 分别为 2 KiB 的 U 栈和内核栈。开启 PMP 后，U 态不能直接访问串口、AMP 或内核对象。同核 U 线程共享的代码区和数据区大小见 [M/U 与 PMP 指南](../../docs/user-mode.md#底层原理与-pmp-布局要点)。

### 计数停止时的 AMP 握手

`user_amp.c` 的 M 线程每次最多等队列 1 秒。若返回 `TX_QUEUE_EMPTY`，它仍调用 `amp_poll()`，再记录 `counter stopped` 和本核最近的 `wch_user_fault.cause`。因此单侧 U 线程退出或异常终止后，M 线程仍可回应对核。若对核确实停止应答，超过 5 秒仍会报 `0xA1`。

官方板 AMP 模式只有 V3F 发送串口日志。V5F 计数停止时，用调试器查看 V5F 的 `producer` 和 `wch_user_fault`。单核运行的 `user_mode.c` 一直等待队列，计数停止时也需用调试器检查。具体见[出错先查哪里](../../docs/user-mode.md#出错先查哪里)。

## USBX 全速设备

在 CH32H417QEU6-R0-1V1 上用能传数据的 USB-A 转 Type-C 线把电脑接到 **P1**。PA11、PA12 分别接 DM、DP，PB3、PB4 用于 CC 下拉。板上另一个 Type-C 口不参与本示例。接线和时钟见[板级说明](../../boards/dual/README.md)。

```powershell
python tools/fetch.py --target ch32h417qeu6 --usbx
$preset = 'dual-usbx-fs'    # WinUSB 改为 'dual-usbx-fs-winusb'
cmake --preset $preset
cmake --build --preset $preset
```

两个预设都只生成 V3F 单核纯 M 态程序。按[原厂工具烧录](../../tools/README.md#用原厂工具烧录)写入 `build/examples/$preset/v3f.bin`，从程序区偏移 `0` 启动。需要 MRS3 工程时运行 `python tools/mrs.py build/examples/$preset --target ch32h417qeu6`，打开 `V3Only` 工程。

| 预设 | Windows 枚举结果 | 如何检查 |
| --- | --- | --- |
| `dual-usbx-fs` | `H417 USBX FS CDC`，序列号 `H417FS0102` | 打开新出现的虚拟串口，关闭本地回显，发送 `H417` 应原样返回。不要选 LinkE 的调试串口 |
| `dual-usbx-fs-winusb` | `H417 USBX FS Bulk`，序列号 `H417FS0103` | 在接口 0 从 `0x01` 写入，从 `0x82` 读回相同字节。整包读按已知长度提交，设备不额外发送结束包 |

WinUSB 接口 GUID 为 `{F7ADB823-FFAC-4625-A5EA-28D0368F363A}`。两种模式都使用演示 VID/PID `1A86:FE0C`，产品须换用授权标识。调试器中 `example_count` 累计成功回显的字节数。

[回显示例](../usbx/README.md)的批量端点最大包长 64 B，[config.h](../usbx/config.h) 分配四块 1 KiB 缓冲区和 8 KiB USBX 内存池。TIM6 专用于 155 µs 包间空闲检测，系统节拍默认使用 SysTick0。需要用常规中断入口对照时，配置时加 `-DWCH_USBFS_FAST_IRQ=OFF`。实现和实测见 [USBX 移植说明](../../docs/usbx.md)。

## USBX 高速设备

CH32H417QEU6-R0-1V1 的 **P2 与 P3 调试口共用 PB8、PB9**。烧录和运行时要分开接线。两个预设都选择 `WCH_USBX_PORT=HS`，一次只在一个核运行 USBX 回显。

```powershell
python tools/fetch.py --target ch32h417qeu6 --usbx
$preset = 'dual-usbx-hs'    # WinUSB 改为 'dual-usbx-hs-winusb'
cmake --preset $preset
cmake --build --preset $preset
```

在 `build/examples/$preset/` 里按运行核选择一份镜像。两个预设都不生成 AMP 镜像。

| 运行 USBX 的核 | 从程序区偏移 `0` 写入 | 启动方式 |
| --- | --- | --- |
| V3F | `v3f.bin` | V3F 直接运行 ThreadX 和 USBX |
| V5F | `v5f_pair.bin` | 组合镜像包含 `v5f_boot` 和 `v5f`，V3F 完成引导后由 V5F 运行应用 |

1. **烧录**时断开 P1、P2，只接 WCH-LinkE。用[原厂工具](../../tools/README.md#用原厂工具烧录)写入所选镜像并回读校验。
2. **运行**时从板端拔掉 LinkE 的整组调试线和供电线，保持 P1 断开。用这款开发板配套的 USB-A 转 USB-A 数据线将 P2 直接接到电脑。上电后先等约 5 秒，固件预留这段时间给调试器，随后切换引脚并启动 USBHS。
3. **重新烧录**时先拔 P2，再只接 LinkE。若调试器无法连接，按板上复位键，在启动后的 5 秒窗口内连接。

| 预设 | Windows 设备与序列号 | 回显检查 |
| --- | --- | --- |
| `dual-usbx-hs` | `H417 USBX Echo`，`H417HS0200` | 打开 CDC ACM 虚拟串口，关闭本地回显，发送 `H417` 后应收到相同内容 |
| `dual-usbx-hs-winusb` | `H417 USBX Bulk`，`H417HS0201` | 在 WinUSB 接口 0 向 `0x01` 写入，从 `0x82` 按已知长度读回并逐字节比对 |

两种模式使用演示 VID/PID `1A86:FE0C`。WinUSB 接口 GUID 为 `{F7ADB823-FFAC-4625-A5EA-28D0368F363A}`，不会出现 COM 口。高速连接时可依次收发 511、512、513 B，分别检查短包、整包和跨包回显。详见 [P2 排错与专项实测](../../docs/usbx.md#h417-p2-高速设备)。

## NetX Duo 直连回显

驱动设计、实测速率和移植步骤见 [docs/netxduo.md](../../docs/netxduo.md)。

在 `CH32H417QEU6` 开发板上使用片内 10/100M PHY，从板载 RJ45 口直连电脑有线网卡（自动协商）。示例固定地址为 `169.254.41.7/16`（出厂 MAC 无效时回退本地地址 `02:57:43:48:04:17`），默认沿用 SysTick0/SysTick1 与 `wfi` 空闲（无需 `TX_NO_WFI`）：

```powershell
python tools/fetch.py --target ch32h417qeu6 --netx
cmake --preset dual-netx
cmake --build --preset dual-netx
```

需要 MRS3 工程时执行 `python tools/mrs.py build/examples/dual-netx`。构建目录会生成三类可从偏移 `0` 烧录的镜像：

- `v3f.bin`：V3F（100 MHz）单独运行 ThreadX 与 NetX Duo 回显。
- `v5f_pair.bin`：V3F 引导镜像配置时钟、ETH PLL 与中断路由并唤醒 V5F，由 V5F（400 MHz）运行 ThreadX 与 NetX Duo 回显。
- `amp_pair.bin`：V3F 运行 [amp.c](amp.c) 维持双核心跳并负责 USART2 串口日志，V5F 运行 [netx.c](netx.c) 同时处理 NetX Duo 回显与 `amp_poll()` 握手。

烧录回读并复位后，待电脑有线网卡获取 `169.254.x.x/16` 地址，可按[单核回显命令](../single/README.md#netx-duo-直连回显)执行 `ping -4 169.254.41.7` 并测试 **UDP 5007** 与 **TCP 5007** 回显。PF0/PF2（AF10）输出 PHY 状态灯，持有串口的核在链路变化时输出 `eth link`；调试器中 `example_count` 计 UDP 回显包数，`tcp_echo_bytes` 计 TCP 回显字节数。

## NetX Duo 应用服务

服务预设使用 CH32H417QEU6 的片内 PHY，纯 M 态。选 `v5f_pair.bin` 运行 V5F 单核，或选 `amp_pair.bin` 使 V3F 同时运行心跳，两者均从偏移 0 烧录并回读校验。单独的 `v5f.bin` 不含引导核。下面的直连客户端使用独立网段，原有状态页和 TLS 回显使用 `169.254.41.7/16`。

### 双栈和加密客户端

用网线将 H417 和对端直连。以下三个镜像独立构建、分别运行，示例的协议实现来自 Eclipse ThreadX NetX Duo。对端可以是开发板或运行相同服务的电脑。

```powershell
python tools/fetch.py --target ch32h417qeu6 --netx
python -m pip install "cryptography>=42"
cmake --preset dual-netx-client
cmake --build --preset dual-netx-client
cmake --preset dual-netx-tls13
cmake --build --preset dual-netx-tls13
cmake --preset dual-netx-dtls
cmake --build --preset dual-netx-dtls
```

| 预设 | 对端准备 | H417 的运行结果 |
| --- | --- | --- |
| `dual-netx-client` | 对端静态 `192.168.41.8/24` 和 `fd00:41::8/64`，DHCPv4 分配 `192.168.41.7`，允许 ICMPv6 回显 | 本机使用 `fd00:41::7/64`，获取 IPv4 租约后依次执行下表业务 |
| `dual-netx-tls13` | 对端 `192.168.41.8` 提供 HTTPS 443、MQTTS 8883，使用本预设生成的服务器身份 | 本机静态 `192.168.41.7/24`，每轮分别建立 TLS 1.3 连接，读取文件并收回发布的消息 |
| `dual-netx-dtls` | 对端 `192.168.41.8` 在 UDP 4444 提供 DTLS 1.2 回显，使用本预设生成的服务器身份 | 本机静态 `192.168.41.7/24`，新建会话，发送 `hello from H417` 并逐字节核对回包 |

| 业务 | 对端要求 |
| --- | --- |
| HTTP、FTP、TFTP | 80、21、69 端口提供同一份 `HELLO.TXT`。HTTP 路径为 `/HELLO.TXT`，FTP 允许匿名只读访问。比较下载长度和 FNV-1a 32 位校验值 |
| WebSocket | 在 TCP 8080 的 `/echo` 完成升级并回显文本帧 `H417` |
| MQTT | 在 TCP 1883 提供 MQTT 3.1.1 代理，允许订阅和发布 `wch/hello`，QoS 0。客户端核对主题和消息 `hello from H417` |

通过调试器查看 `client_status`、`secure_status` 或 `dtls_status`。等待 `rounds` 增加后再读各项状态，成功码为 0。DTLS 用 `attempts` 和 `received` 区分发起次数与收到正确回显的次数。AMP 下可从 V5F 读取这些变量。单项出错后会重试，启动时的零值不代表通过。

`dual-netx-client` 中的 IPv6 用于邻居发现和 ICMPv6，应用层连接使用 IPv4。要在 IPv6 上收发应用数据，请选择下节的 `dual-netx-v6`。DHCP 服务器需要接收以太网广播，若开启 IPv6 后无法获取地址，先检查对端 MAC 的广播过滤位。双栈时要按 `NX_IP_PACKET` 计算 TCP 控制包空间，沿用固定 80 字节可能使 SYN 无法发出。DTLS 握手包会借用传输队列字段，驱动在复制 UDP 报文后需要及时通知 NetX 发送完成。

两个加密预设分别生成自己的测试身份。将对应构建目录的 `netx_credentials.h` 仅用于对端服务器，H417 只包含 `netx_trust.h`。重新生成证书后要同步重建两端。[netx_suites.h](netx_suites.h) 选择官方 P-256、ECDSA 和 AES-128-GCM 方法，[netx_peer.h](netx_peer.h) 配置信任、核对完整叶证书并以构建时间加开机节拍估算 UTC。示例限隔离网络使用，部署前替换为可信时钟和实际的证书管理流程。详见[凭据说明](../../tools/dual/README.md)。

### 直连协议示例

用网线直连两块板，按下表选择一个预设。除单独注明的配置外，H417 使用 `192.168.41.7/24`，对端使用 `192.168.41.8/24`。这些示例只用于隔离网络，尤其不要把 DHCP 服务、匿名文件写入、明文管理或演示信箱接入办公网络。

```powershell
python tools/fetch.py --target ch32h417qeu6 --netx --filex
$preset = "dual-netx-files"
cmake --preset $preset
cmake --build --preset $preset
```

各预设在 `build/examples/<预设>/` 下独立生成 `v5f_pair.bin` 与 `amp_pair.bin`。AMP 下由 V3F 维持心跳，在 V5F 的调试器中查看 `app_status`。先观察连接数、轮次或报文计数增长，再检查返回码。上传版本沿用 `client_status`。两块板应分别运行一对互补的程序。

| 预设 | H417 行为 | 对端配置与预期结果 |
| --- | --- | --- |
| `dual-netx-v6` | 申请 DHCPv6 非临时地址，通过 IPv6 运行 UDP、HTTP 和 MQTT，参加 IGMP 和 MLD 组 | IPv6 地址为 `fd00:41::8/64`，分配 `fd00:41::7`。按上节提供 HTTP、MQTT。在 UDP 4178 接收单播及 `239.41.0.7`、`ff02::417` 的组播，回送到 4177，组播回到原组。查看 `echo`、`igmp`、`mld`、`http`、`mqtt` |
| `dual-netx-files` | 开启 DHCPv4，给唯一对端分配 `192.168.41.8`。FTP 和 TFTP 共用 32 KiB FileX 内存盘 | 对端先申请租约，再通过匿名 FTP、TFTP 上传和交叉下载。重启后文件消失。网关和 DNS 选项为本机地址，示例不向外转发 |
| `dual-netx-upload` | 在上节双栈客户端基础上开启 `WCH_NETX_UPLOAD`，读完后分别写入 `H417F.BIN` 和 `H417T.BIN` | 对端须开放 FTP 和 TFTP 写权限。两份文件各 1301 字节，均为从 A 开始循环的英文字母。检查 `ftp_put`、`tftp_put`。普通客户端预设默认关闭写入 |
| `dual-netx-websecure` | TLS 1.3 端口 443 上 `GET /` 返回 `H417`。在 8080 和 443 的 `/echo` 分别处理 WS 和 WSS | 依次发起 HTTPS、WS、WSS 请求。文本和二进制消息限制为 1024 字节。两个端口串行服务，关闭一条连接后再测下一条 |
| `dual-netx-wss` | 校验服务器证书，升级至 WSS 并收发 257 字节二进制消息 | 对端在 TLS 1.3 的 443 端口提供 `/echo`，客户端成功后 `checks`、`upgrades`、`echoes` 递增 |
| `dual-netx-datagrams` | UDP 5683 提供 CoAP，DTLS 1.2 的 5684 提供 CoAPS，每次处理一个安全会话 | `GET /status` 返回 2.05 和文本 `H417`，未知路径返回 4.04。支持确认型和非确认型请求，未实现观察和分块传输 |
| `dual-netx-dispatch` | AutoIP 首选 `169.254.41.7`，提供只读 SNMP、Telnet 文本回显、BSD UDP 回显和 SMTP/POP3 客户端 | 对端使用 `169.254.41.8/16`。用 `public` 读取 `sysDescr.0`，预期 `CH32H417`。TCP 23 和 UDP 7417 返回原文。SMTP 25 接收消息并放入 POP3 110 的本地信箱，演示账号 `h417` 和口令 `demo`。检查正文 `H417 online` |
| `dual-netx-media` | 使用 NetX PTP 软件时钟，RTSP 服务监听 TCP 554。收到 PLAY 后按每包 160 个采样发送 PCMU 静音流 | 对端提供 UDP PTPv2 主钟，域号 0。通过 `rtsp://192.168.41.7:554/live` 查询 SDP、协商单播端口并播放，再发 TEARDOWN。检查 `syncs`、`frames` 和 `stops`。软件授时只能验证协议功能 |
| `dual-netx-access` | 物理接口 0 发起 PPPoE 发现，建立会话后附加 PPP 逻辑接口 | 对端提供 PPPoE 接入服务和 PPP 地址分配，无 PAP/CHAP。LCP、IPCP 完成后查看会话 ID、分配的 IPv4 地址和 `replies`。此示例经网线运行 PPP |
| `dual-netx-ssh` | 使用 NetX TCP 连接 22 端口，校验 SSH 主机密钥，依次打开 `echo` 和 `sftp` 子系统 | 对端使用生成的主机私钥，接受演示用户 `h417`。回显 `NetX H417`，支持 SFTP v3 对 `/h417.bin` 的打开、写入、关闭和读回。数据为 513 字节。未提供交互式终端 |

TLS 和 DTLS 预设需要 Python 的 `cryptography>=42`。[netx_identity.h](netx_identity.h) 为服务器加载证书。H417 用作服务器时，对端使用同目录的 `netx_trust.h`。作为 WSS 客户端时，H417 使用该信任头，对端使用 `netx_credentials.h`。WS 服务端处理 HTTP 升级、分片和控制帧，CoAP 提供单个资源，两者共用官方 NetX 传输层和安全会话。

SSH 另需执行 `python tools/fetch.py --target ch32h417qeu6 --ssh`。该版本的 NetX Secure 提供 TLS、DTLS、证书服务。SSH 与 SFTP 使用独立的 wolfSSH 及 wolfCrypt，见[配置及许可](../../configs/dual/ssh/README.md)。[netx_ssh_io.h](netx_ssh_io.h) 包装 NetX TCP 读写和硬件熵。用构建生成的 `ssh_peer.h` 配置对端，H417 仅包含 `ssh_client.h`。两端不得混用不同构建目录的凭据，生成文件与镜像仅供台架使用。详见[凭据说明](../../tools/dual/README.md)。

### Addons 状态页和客户端

将下列主机地址改为电脑有线网卡的 IPv4 地址，与板卡处于同一网段。即使以前拉取过 NetX Duo，也需再运行一次依赖命令以补齐组件。

```powershell
python tools/fetch.py --target ch32h417qeu6 --netx --filex
cmake --preset dual-netx-addons -DWCH_NETX_PEER_IP=169.254.156.118
cmake --build --preset dual-netx-addons
```

烧录后访问 [板上状态页](http://169.254.41.7/) 或执行 `curl.exe --noproxy "*" http://169.254.41.7/status.json`。网页每 3 秒刷新。Web 服务器用回调生成内容，无需格式化或挂载磁盘。客户端等待对端时仍可查看网页。

| 服务 | 直连主机需提供的功能 | 观察方法 |
| --- | --- | --- |
| DNS | UDP 53 为 `broker.test` 返回 A 记录 | 约每 10 秒查询，查看 `dns` 和 `dns_answers` |
| SNTP | UDP 123 返回单播时间 | `sntp_updates` 递增，`sntp_seconds` 为 NTP 秒数，不改板上 RTC |
| MQTT | TCP 1883 上的本地 MQTT 代理，允许客户端 `wch-h417` 连接 | 先订阅 `wch/h417/out`，再向 `wch/h417/in` 发布不超过 1024 字节的消息，核对原文及 `mqtt_echoes`。连接断开后客户端会重试 |

这三项都直接访问 `WCH_NETX_PEER_IP`，DNS 查询独立于 MQTT。只应在隔离的测试网络中使用明文 HTTP 和 MQTT。其他协议和依赖见[选择 NetX Duo Addons](../../cmake/README.md#选择-netx-duo-addons)。

如果主机端口 123 已被系统时间服务占用，可让测试服务监听另一个 UDP 端口，并在配置命令中追加 `-DWCH_NETX_SNTP_PORT=10123` 等相同端口号。仅改变服务端端口。需要在本地链路上通过 mDNS 发现板卡时，追加 `-DWCH_NETX_ADDONS=mdns`，重新构建后板卡会发布 `h417.local` 的 A 记录。该选项同时启用 MAC 组播过滤。

### NetX Secure 回显

```powershell
python tools/fetch.py --target ch32h417qeu6 --netx
python -m pip install "cryptography>=42"
cmake --preset dual-netx-secure
cmake --build --preset dual-netx-secure
```

默认使用构建目录生成的 30 天 P-256 演示证书。每次更换凭据须重新烧录，并让客户端信任同一构建目录的 `netx_server.pem`。自备 PEM、证书更新和私钥保管见[凭据工具](../../tools/dual/README.md)。私钥随头文件编入固件，含私钥的文件、工程和固件都不要提交或分发。

烧录后可在仓库根目录运行以下命令。客户端校验证书和板卡 IP，发送一条消息，正常时显示 TLS 版本、套件名和 `b'H417'`。

```powershell
@'
import socket, ssl
ctx = ssl.create_default_context(cafile="build/examples/dual-netx-secure/netx_server.pem")
with socket.create_connection(("169.254.41.7", 8443), timeout=10) as tcp:
    with ctx.wrap_socket(tcp, server_hostname="169.254.41.7") as tls:
        tls.sendall(b"H417")
        with tls.makefile("rb") as stream:
            print(tls.version(), tls.cipher()[0], stream.read(4))
        tls.unwrap().close()
'@ | python -
```

仅启用 TLS 1.2 和 `ECDHE-ECDSA-AES128-GCM-SHA256`，一次服务一个 TCP 连接，空闲约 10 秒后释放。板端查看 `tls_handshakes`、`tls_echo_bytes`、`tls_errors` 和 `tls_last_error`。这是原始 TLS 字节流，网页使用上面的 Addons 预设。

### 同时运行 mDNS、TLS 和 Crypto

在同一块板上使用三组组件时，准备好上节的依赖，再运行以下命令。

```powershell
cmake --preset dual-netx-secure-mdns
cmake --build --preset dual-netx-secure-mdns
```

该预设打开 `WCH_NETX_TLS_MDNS`，通过 NetX Duo 的 mDNS Addon 发布 `h417.local`，NetX Secure 使用 NetX Crypto 提供 TLS 1.2 服务。两个服务都只编译服务端，普通 `dual-netx-secure` 保留 TLS 客户端代码。每个构建目录有自己的凭据。运行上面的 Python 示例时，将证书路径换成 `build/examples/dual-netx-secure-mdns/netx_server.pem`，将 `server_hostname` 改成 `"h417.local"`。支持 mDNS 的电脑也可用该名称代替 TCP 连接地址。

### 在自己的协议线程中使用

[netx_service.c](netx_service.c) 创建 40 个主包、8 个 TCP 控制包、IP 线程及独立的链路管理线程。管理线程每 10 ms 维护 PHY 和 AMP 心跳。按 [netx_service.h](netx_service.h) 实现 `netx_service()` 即可使用已启动的 IP 和包池。服务函数可阻塞，返回前须清理自建对象，链路可用时管理框架会重新调用。保持 SysTick 为 ThreadX 专用，内核启动后禁止使用原厂 SDK 的 `Delay_Init`、`Delay_Ms`、`Delay_Us`。

## 改成自己的应用

- 接入外设中断时，不要直接写 `__attribute__((interrupt))` 函数，请按 [ThreadX 移植文档](../../docs/threadx.md#5-接节拍和自己的外设中断)用 `WCH_THREADX_IRQ` 把向量绑到普通 C 回调，在回调里以 `TX_NO_WAIT` 唤醒线程。
- 双核应用若沿用 `amp.c` 心跳通道，请保持高频调用 `amp_poll()`（避免触发 5 秒对端超时 `0xA1`）；不需要该通道时可直接以 [basic.c](basic.c) / [queue.c](queue.c) 为起点，替换成自己的 IPC 或共享内存协议。
