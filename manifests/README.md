<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 第三方依赖版本锁定清单与升级核对步骤。 -->

# 依赖清单（`manifests/`）

- [targets.json](targets.json) 按完整目标名登记，`default` 指定默认板。条目可以是配置对象或 `profiles` 中的键。`series` 按芯片核数选择 `single` 或 `dual` 目录，`soc` 是具体芯片系列，`sdk`、`port` 和 `gcc` 分别选择依赖、端口和编译器主版本。`flash`、`ram` 以 KiB 为单位，`core` 选内核，`define` 指定原厂型号宏。
- [versions.cmake](versions.cmake) 锁定每个 EVT 的版本、官网文件地址、SHA-256、目录和解压范围。ThreadX 使用 `TX_*`，可选的 [FileX](https://github.com/eclipse-threadx/filex/tree/v6.5.2.202603_rel)、[LevelX](https://github.com/eclipse-threadx/levelx/releases/tag/v6.5.2.202603_rel)、[NetX Duo](https://github.com/eclipse-threadx/netxduo/releases/tag/v6.5.2.202603b_rel) 和 [USBX](https://github.com/eclipse-threadx/usbx/releases/tag/v6.5.2.202603_rel) 分别使用 `FX_*`、`LX_*`、`NX_*`、`UX_*`。各组件单独记录发布标签和完整提交号。

青稞的 `port` 统一填 `qingke`。V2A、V2C 用 `ilp32e`，其他已登记内核用 `ilp32` 或 `ilp32f`。[端口构建](../cmake/ports/README.md)根据 ABI 决定用 `e/` 还是 `i/`。

例如 `ch32h417qeu6` 的 `sdk` 是 `H417`，对应 `WCH_H417_*`。当前使用 `CH32H417EVT-1.81` 和 `v6.5.2.202603b_rel`。多个板可共用一个包。每个键只写一条 `set(KEY "值")`，不在这里拼路径或展开 CMake 变量。以分号分隔的 `INCLUDE` 是包内文件名前缀，`ROOT` 是解压后相对版本目录的例程路径。

[CMake](../cmake/dependencies.cmake) 和 [Python](../tools/target.py) 读取相同清单。运行 `python tools/fetch.py --list-targets` 可以查看板型与实际版本，不会下载。

[versions.cmake](versions.cmake) 中的 `WS_*` 和 `WC_*` 分别锁定可选的 wolfSSH 和 wolfSSL。升级时同步核对 [SSH 编译单元](../cmake/dual/netx-ssh.cmake)、[配置头](../configs/dual/ssh/README.md)和 [MRS3 导出](../tools/mrs.py)。

## 升级 EVT 或 Eclipse ThreadX 组件版本

单核系列对照见 [ThreadX 内核文档](../docs/threadx.md#适配情况)。CH564 和 CH581M 走本机原厂 MRS3 模板，`mrs://` 只定位到安装目录，查找路径见[工具说明](../tools/README.md)。修改这些包时也要更新摘要，并核实版本号来源。

1. 核实新版本包的官方来源，算好压缩包 SHA-256（Eclipse 组件同时核对 ZIP 注释里的 Git 提交号），更新 `versions.cmake`。FileX 升级时核对 [Generic 端口和 RAM 盘驱动](../cmake/single/filex.cmake)。NetX Duo 升级时复核 [NetX、Secure 和 Crypto 三份端口头](../cmake/netx.cmake)的实现和摘要，以及 [Addons 源文件清单](../cmake/netx-addons.cmake)。重新检查[只读 HTTP 回调](../docs/netxduo.md#只读-http-回调)和 [TLS 连接关闭](../docs/netxduo.md#tls-连接关闭)，确认新版本是否还需生成副本，再处理 `NX_WEB_SERVER_SHA` 和 `NX_SECURE_RECEIVE_SHA`。USBX 升级时核对 [Generic 端口和设备栈源文件](../cmake/single/usbx.cmake)。
2. 运行 `python tools/fetch.py --target ch32h417qeu6` 校验缓存并按需解压到 `third_party/`。其他板换成对应的料号。升级 LevelX 时运行 `python tools/fetch.py --target ch32v307rct6 --levelx`，同时核对 FileX、LevelX 的源文件清单和 NOR 驱动接口。发现本地改过的原厂文件时会停止。
3. 换空目录构建，核对启动汇编、链接脚本和向量表，再用仓库外的移植验收工具校验新生成的 ELF 和 BIN。保留旧版的固件摘要以便比对。
