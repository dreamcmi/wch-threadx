<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 第三方依赖版本锁定清单与升级核对步骤。 -->

# 依赖清单（`manifests/`）

- [targets.json](targets.json) 按完整目标名登记，`default` 指定默认板。条目可以是配置对象或 `profiles` 中的键。`series` 按芯片核数取 `single` 或 `dual`，决定 `boards/`、`cmake/` 和 `tools/` 各自使用哪个子目录。`soc` 标识具体芯片系列，`sdk`、`port` 和 `gcc` 分别选择依赖、端口和编译器主版本。`flash`、`ram` 以 KiB 为单位，`core` 选内核，`define` 指定原厂型号宏。
- [versions.cmake](versions.cmake) 锁定每个 EVT 的版本、官网文件地址、SHA-256、目录和解压范围。ThreadX 使用 `TX_*`，可选的 [FileX](https://github.com/eclipse-threadx/filex/tree/v6.5.2.202603_rel)、[LevelX](https://github.com/eclipse-threadx/levelx/releases/tag/v6.5.2.202603_rel)、[NetX Duo](https://github.com/eclipse-threadx/netxduo/releases/tag/v6.5.2.202603b_rel) 和 [USBX](https://github.com/eclipse-threadx/usbx/releases/tag/v6.5.2.202603_rel) 分别使用 `FX_*`、`LX_*`、`NX_*`、`UX_*`。各组件单独记录发布标签和完整提交号。

`usbx_iso` 单独列出可构建 [USBX 等时示例](../ports/usbx/README.md#等时传输)的完整料号。数组首项是未指定 `WCH_USBX_PORT` 时的默认值，已有预设指定的端口优先。登记前先核对该封装引出的 USB 引脚、参考时钟、IRQ 和可用计时器。其他设备类仍按各自的板型限制选择。

`usbx_single` 按 SDK 指定全速和高速的板级目录、系统时钟宏与节拍频率。封装没有引出外部晶振脚时，[usb_profile](../tools/target.py) 选择对应的内部时钟。`usbx_shared_sdi` 标出 USBFS 与调试口复用的封装。`usbx_fs2` 和 `usbx_hs2` 分别允许用 `WCH_USBX_FS2` 和 `WCH_USBX_HS2` 选择第二个控制器，每个镜像只用其中一路。

`usbx_usbd` 记录 V203、V208 的[独立 USBD](../boards/single/usbd/README.md)。`only` 中的封装只引出这一口，`optional` 中的封装默认走 USBHD，加 `-DWCH_USBX_USBD=ON` 才改用 USBD。`shared_sdi` 只对 USBD 生效。三种切换都保留 `WCH_USBX_PORT` 的速度分类，构建目录的 `wch-target.json` 另用 `usbx_controller` 标出 USBFS2、USBHS2 或 USBD。

青稞的 `port` 统一填 `qingke`。V2A、V2C 用 `ilp32e`，其他已登记内核用 `ilp32` 或 `ilp32f`。[端口构建](../cmake/ports/README.md)根据 ABI 决定用 `e/` 还是 `i/`。

例如 `ch32h417qeu6` 的 `sdk` 是 `H417`，对应 `WCH_H417_*`。当前使用 `CH32H417EVT-1.81` 和 `v6.5.2.202603b_rel`。多个板可共用一个包。每个键只写一条 `set(KEY "值")`，不在这里拼路径或展开 CMake 变量。以分号分隔的 `INCLUDE` 是包内文件名前缀，`ROOT` 是解压后相对版本目录的例程路径。

[CMake](../cmake/dependencies.cmake) 和 [Python](../tools/target.py) 读取相同清单。运行 `python tools/fetch.py --list-targets` 可以查看板型与实际版本，不会下载。

[versions.cmake](versions.cmake) 中的 `WS_*` 和 `WC_*` 分别锁定可选的 wolfSSH 和 wolfSSL。复现历史工程时核对 [SSH 编译单元](../cmake/dual/netx-ssh.cmake)及[配置头](../configs/ssh/user_settings.h)。

## 升级 EVT 或 Eclipse ThreadX 组件版本

单核系列对照见 [ThreadX 内核文档](../docs/threadx.md#适配情况)。CH564 和 CH581M 走本机原厂 MRS3 模板，`mrs://` 只定位到安装目录，查找路径见[工具说明](../tools/README.md)。修改这些包时也要更新摘要，并核实版本号来源。

1. 核实新版本包的官方来源，算好压缩包 SHA-256（Eclipse 组件同时核对 ZIP 注释里的 Git 提交号），更新 `versions.cmake`。FileX 升级时核对 [Generic 端口和 RAM 盘驱动](../cmake/examples.cmake)。NetX Duo 升级时复核 [NetX、Secure 和 Crypto 三份端口头](../cmake/netx.cmake)的实现和摘要，以及 [Addons 源文件清单](../cmake/netx-addons.cmake)。重新检查[HTTP 服务器的请求回调](../docs/netxduo.md#http-服务器的请求回调)和 [TLS 连接关闭](../docs/netxduo.md#tls-连接关闭)，确认 TLS 接收逻辑是否仍需生成副本并核对 `NX_SECURE_RECEIVE_SHA`。USBX 升级时核对 [Generic 端口和设备栈源文件](../cmake/usbx.cmake)。
2. 运行 `python tools/fetch.py --target ch32h417qeu6` 校验缓存并按需解压到 `third_party/`。其他板换成对应的料号。升级 LevelX 时运行 `python tools/fetch.py --target ch32v307rct6 --levelx`，同时核对 FileX、LevelX 的源文件清单和 NOR 驱动接口。发现本地改过的原厂文件时会停止。
3. 换空目录构建，核对启动汇编、链接脚本和向量表，再用仓库外的移植验收工具校验新生成的 ELF 和 BIN。保留旧版的固件摘要以便比对。
