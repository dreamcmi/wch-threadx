<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 依赖准备、MRS3 工程导出及原厂烧录说明。 -->

# 构建与工程导出工具（`tools/`）

在仓库根目录运行命令。使用 Windows、Python 3.10+、CMake 3.26+、Ninja 和 MounRiver Studio 3 自带的 WCH GCC 12。运行 `python -m pip install -r tools/requirements.txt` 可安装[指定版本的 Ninja](requirements.txt)。构建 NetX Secure 示例时，在 CMake 使用的 Python 环境中另运行 `python -m pip install "cryptography>=42"`，用于生成或检查测试凭据。

## 常用命令

| 命令 | 用途 |
| --- | --- |
| [`python tools/fetch.py --target <料号>`](fetch.py) | 按[版本清单](../manifests/versions.cmake)核对 SHA-256 和 ThreadX 提交号，解压到 `third_party/`，遇到已修改的原厂文件会保留原件并报错 |
| [`python tools/fetch.py --target ch32v317wcu6 --filex`](fetch.py) | 准备 [FileX RAM 盘](../docs/filex.md)所需的文件系统、RAM 盘驱动和 Generic 端口 |
| [`python tools/fetch.py --target ch32v307rct6 --levelx`](fetch.py) | 准备 CH32V307RCT6 内部 Flash 和外部 SPI NOR 所需的 FileX、LevelX |
| [`python tools/fetch.py --target ch32v307vct6 --netx`](fetch.py) | 额外校验并准备 NetX Duo，用于 `single-netx` 预设 |
| [`python tools/fetch.py --target ch32v317wcu6 --netx`](fetch.py) | 准备 CH32V317WCU6 的 `single-netx-v317` 和 `single-netx-crypto-v317` 预设依赖 |
| [`python tools/fetch.py --target ch32h417qeu6 --netx`](fetch.py) | 准备 H417 的 `dual-netx`、`dual-netx-crypto`、`dual-netx-secure` 和 `dual-netx-secure-mdns` 预设依赖 |
| [`python tools/fetch.py --target ch32h417qeu6 --netx --filex`](fetch.py) | 准备 `dual-netx-addons` 所需的 NetX Duo 和 FileX，默认 Web 服务端也需要 FileX |
| [`python tools/fetch.py --target ch32v317wcu6 --usbx`](fetch.py) | 准备 [USBX 单口和双口预设](../cmake/single/README.md#usbx-设备)使用的设备栈、设备类和 Generic 端口 |
| [`python tools/fetch.py --target ch32h417qeu6 --usbx`](fetch.py) | 准备 H417 的 USBFS 和 USBHS 设备示例依赖，支持 CDC ACM 和 WinUSB |
| [`python tools/mrs.py <构建目录>`](mrs.py) | 读取 CMake 配置和编译清单，核对目标、源码和 ABI，导出单核或双核 MRS3 工程 |

用 `python tools/fetch.py --list-targets` 查看板型。省略料号时准备默认 H417 开发板，`--all` 准备所有板型的原厂包和 ThreadX。按需追加 `--filex`、`--levelx`、`--netx` 或 `--usbx` 下载相应组件。`--levelx` 已包含 `--filex`。导出时可加 `--target <料号>` 核对构建目录。

`--netx` 从同一个官方发布包准备 NetX Duo、Addons、NetX Secure 和 NetX Crypto。以前只准备过核心协议栈的工作区需重新运行对应的 `fetch.py` 命令。通过 `WCH_NETX_ADDONS` 选用 `web`、`http`、`ftp`、`tftp` 或 `all` 时追加 `--filex`。仅使用相应的客户端时见[组件选择说明](../cmake/README.md#选择-netx-duo-addons)。

`python tools/fetch.py --target ch32h417qeu6 --ssh` 额外准备可选的 wolfSSH 与 wolfSSL，并同时准备 NetX Duo。只运行其他协议时无需选择该选项。凭据生成见[双核工具说明](dual/README.md)。

准备 FileX 依赖、配置构建目录和导出 MRS3 工程时，工具会按 `.cache/filex.zip` 核对 `common/src` 下的 C 文件清单。选择 LevelX 时还会按 `.cache/levelx.zip` 核对 LevelX 的完整清单。NOR 驱动只编译 `lx_nor_flash_*.c`，排除模拟器 `lx_nor_flash_simulator.c`。缺文件时重新运行上表对应的依赖准备命令。如果多了文件，先把本地源码移出原厂目录，工具会保留原件并列出文件名。

[target.py](target.py) 统一读取板型、SDK 和 ABI。[单核构建](single/README.md)由 CMake 调用 `single/prepare.py` 准备启动、链接和时基配置。[双核构建](../cmake/dual/README.md)自动合并 BIN。移植验收时，另用仓库外的测试工具复核 ELF、BIN 与编译配置。

## 用原厂工具烧录

按[快速上手](../README.md#先跑起来)完成构建，从同一构建目录选取下表中的文件。修改示例、时基或 ABI 后，请重新配置并完整构建。

| 运行方式 | 交给原厂工具的文件 | 文件内容 |
| --- | --- | --- |
| 单核芯片 | `single.bin` | 单核应用 |
| H4 仅 V3F | `v3f.bin` | V3F 应用 |
| H4 仅 V5F | `v5f_pair.bin` | V3F 引导和 V5F 应用 |
| H4 双核 AMP | `amp_pair.bin` | V3F 与 V5F 各自的应用 |

使用与芯片和调试器匹配的沁恒原厂工具（如 WCH-LinkUtility）。写入会覆盖板上固件，请先核对完整料号、芯片 ID、Flash 容量和分区。上表各文件均从程序区起始位置（偏移 `0x0`）写入。若工具要求填绝对地址，按目标芯片的程序区基址填写。

H4 组合文件已将 V5F 放在文件偏移 `0x10000`。不要再手动增加偏移，也不要单独写入 `v5f.bin` 来启动 V5F。完成后独立回读并与所选 BIN 比较，一致后再复位运行。

## 如果 MRS3 没装在默认目录

按本机实际安装位置设置环境变量。`WCH_MRS_ROOT` 指向包含 `SDK` 的 WCH 目录，用于 CH564、CH581M 模板和单核器件信息。

```powershell
$wch = 'C:\MounRiver\MounRiver_Studio3\resources\app\resources\win32\components\WCH'
$env:WCH_MRS_ROOT = $wch
$env:WCH_GCC_BIN = "$wch\Toolchain\RISC-V Embedded GCC12\bin"
```

## 导出 MounRiver Studio 3（MRS3）工程

单核例程用 `python tools/mrs.py build/examples/ch592x-release`，工程在对应目录的 `mrs3/` 下，直接打开 `.wvproj`。导出器使用 CH32V006EVT-1.72 中可读的工程格式模板，直接从校验过的 ZIP 中读取模板。首次使用时如无缓存，需要联网准备此包。型号、指令集、启动文件和源文件都来自真实目标。遇到本机器件库缺少精确料号的提示，先核实器件再调试。

按[根目录快速上手](../README.md#先跑起来)完成 CMake 配置，NetX Secure 还需生成凭据。导出器用 `wch-target.json`、`CMakeCache.txt` 和 `compile_commands.json` 的 `output` 字段区分各编译目标，并复制生成的启动、链接等文件。下面的命令导出双核 Release 工程。

```powershell
python tools/mrs.py build/examples/dual-release
```

执行完会在 `build/examples/dual-release/mrs3/` 下生成 `V3Only`、`V5Only`、`AMP` 三个独立目录，用 MRS3 打开对应目录里的 `.wvsln` 即可（`V5Only` 里也会同时带上 V3F 的引导工程 `v5f_boot`）。导出时所有路径都写成相对路径，不会把你本机绝对路径写死进去。

导出其他示例时换用对应的构建目录，例如 `build/examples/dual-user` 或 `build/examples/dual-netx`。

- CH32V307RCT6 的 FileX 和 LevelX 示例按介质分开导出。片内 Flash 用 `python tools/mrs.py build/examples/single-levelx-v307-internal`，外部 SPI NOR 用 `python tools/mrs.py build/examples/single-levelx-v307-spi`。导出器核对 `WCH_LEVELX_MEDIA`、镜像清单、编译宏和实际驱动，只保留选中介质的源文件。更改 `WCH_STORAGE_MHZ` 后要重新配置、构建并导出。切换介质时请打开对应构建目录下的 `mrs3/ThreadX_CH32V307RCT6/ThreadX_CH32V307RCT6.wvproj`。保留片内卷时，烧录前还需确认工具只擦除程序占用的页，避免整片擦除。
- H417 USBFS 只导出 `V3Only`。CDC ACM 用 `python tools/mrs.py build/examples/dual-usbx-fs`，WinUSB 用 `python tools/mrs.py build/examples/dual-usbx-fs-winusb`。打开对应目录下的 `mrs3/V3Only/ThreadX_V3Only.wvsln`。导出器按 CMake 的实际配置选择快速中断入口。保留 `Board/usbfs.c` 和 `SoC/usbfs.c` 两个同名文件，分别负责 P1 接线和 TIM6 计时。用 CMake 产物烧录时选 `v3f.bin`。
- H417 USBHS 使用 P2，导出 `V3Only` 和 `V5Only` 两种独立运行模式。CDC ACM 用 `python tools/mrs.py build/examples/dual-usbx-hs`，WinUSB 用 `python tools/mrs.py build/examples/dual-usbx-hs-winusb`。V5F 单核运行时打开 `mrs3/V5Only/ThreadX_V5Only.wvsln`，保留 V3F 引导工程和两核各自的 `Generated/layout.ld`。V5F 脚本把 `.usb_dma` 放在 USBHS 可访问的 SRAM 中，V3F 引导脚本检查堆栈与该区域是否重叠。使用 CMake 产物时，V3F 选 `v3f.bin`，V5F 选 `v5f_pair.bin`。
- `single-netx-crypto-v317` 和 `dual-netx-crypto` 只引入独立 Crypto 库，无需以太网。双核预设保留三种模式，AMP 由 V5F 运行 Crypto 示例。
- `dual-netx-addons`、`dual-netx-secure` 和 `dual-netx-secure-mdns` 仅导出 `V5Only`、`AMP`。网络服务在 V5F 上运行。导出器按 CMake 选择的组件加入源码和 FileX 依赖。状态页使用[只读 HTTP 回调副本](../docs/netxduo.md#只读-http-回调)，TLS 工程使用[接收副本](../docs/netxduo.md#tls-连接关闭)，上游同名文件不重复编译。保留工程的 `-Os` 优化设置，控制 V5F 代码体积。

若尚未构建 NetX Secure 固件，可先单独生成凭据再导出。

```powershell
cmake --preset dual-netx-secure
cmake --build build/examples/dual-netx-secure --target netx_credentials
python tools/mrs.py build/examples/dual-netx-secure
```

**只使用测试私钥。** 两个 V5F 工程的 `Generated/netx_credentials.h` 含明文私钥。请勿提交或分发构建目录、导出工程或固件。更换凭据后重新构建并导出，测试客户端加载同次生成的 `netx_server.pem`。自备证书和私钥的用法见[双核示例工具](dual/README.md)。

使用已导出的工程时，请注意以下事项。

- 新增示例源文件、修改 Addons 列表、整数模式、定时器编号、[TraceX 追踪选项](../docs/tracex.md)或切换 Debug / Release 预设后，先确认 CMake 配置成功，再运行 `mrs.py` 重新导出，避免旧工程自动编译无关文件。
- H417 USBFS、USBHS 和 [V317 单口预设](../cmake/single/README.md#usbx-设备)使用同一套 [USBX 示例](../examples/usbx/README.md)。导出时保留 `echo.c`、`device.c`，再按预设选用 `cdc_acm.c` 或 `winusb.c`。切换控制器或设备类后请重新配置并导出。H417 和 V317 的 USBHS 共用接口头，导出器按芯片选择 `ux_dcd_wch_h417.c` 或 `ux_dcd_wch.c`。
- V317 双口预设需要两套不同的编译宏和静态库符号重命名，`mrs.py` 会拒绝导出，请直接使用 CMake 构建。
- 仓库的自动化验证针对 CMake 产物。`mrs.py` 已验证工程导出，MRS3 图形界面里的编译、烧录和单步调试列在[适配计划](../ROADMAP.md)中。
