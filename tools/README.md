<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 依赖准备、MRS3 工程导出及原厂烧录说明。 -->

# 构建与工程导出工具（`tools/`）

在仓库根目录运行命令。使用 Windows、Python 3.10+、CMake 3.26+、Ninja 和 MounRiver Studio 3 自带的 WCH GCC 12。运行 `python -m pip install -r tools/requirements.txt` 可安装[指定版本的 Ninja](requirements.txt)。只有单独使用[凭据工具](dual/README.md)时才需另装 `cryptography`。

## 常用命令

| 命令 | 用途 |
| --- | --- |
| [`python tools/fetch.py --target <料号>`](fetch.py) | 按[版本清单](../manifests/versions.cmake)核对 SHA-256 和 ThreadX 提交号，解压到 `third_party/`，遇到已修改的原厂文件会保留原件并报错 |
| [`python tools/fetch.py --target ch32v317wcu6 --filex`](fetch.py) | 准备 [FileX RAM 盘](../docs/filex.md)所需的文件系统、RAM 盘驱动和 Generic 端口 |
| [`python tools/fetch.py --target ch32v307rct6 --levelx`](fetch.py) | 准备 CH32V307RCT6 内部 Flash 和外部 SPI NOR 所需的 FileX、LevelX |
| [`python tools/fetch.py --target ch32v307vct6 --netx`](fetch.py) | 额外校验并准备 NetX Duo，用于 `single-netx` 预设 |
| [`python tools/fetch.py --target ch32v317wcu6 --netx`](fetch.py) | 准备 CH32V317WCU6 的 `single-netx-v317` 和 `single-netx-crypto-v317` 预设依赖 |
| [`python tools/fetch.py --target ch32h417qeu6 --netx`](fetch.py) | 准备 H417 的 `dual-netx`、`dual-netx-crypto`、`dual-netx-tls`、`dual-netx-mqtt` 和 `dual-netx-ipv6` |
| [`python tools/fetch.py --target ch32h417qeu6 --netx --filex`](fetch.py) | 准备 `dual-netx-http`、`dual-netx-https` 服务端所需的 NetX Duo 和 FileX |
| [`python tools/fetch.py --target ch32v317wcu6 --usbx`](fetch.py) | 准备 [USBX 高速或全速单口工程](../cmake/single/README.md#usbx-设备)使用的设备栈、设备类和 Generic 端口 |
| [`python tools/fetch.py --target ch32h417qeu6 --usbx`](fetch.py) | 准备 H417 的 USBFS 和 USBHS 设备示例依赖，支持 CDC ACM 和 WinUSB |
| [`python tools/mrs.py <构建目录>`](mrs.py) | 读取 CMake 配置和编译清单，核对目标、源码和 ABI，导出单核或双核 MRS3 工程 |

用 `python tools/fetch.py --list-targets` 查看板型。省略料号时准备默认 H417 开发板，`--all` 准备所有板型的原厂包和 ThreadX。按需追加 `--filex`、`--levelx`、`--netx` 或 `--usbx` 下载相应组件。`--levelx` 已包含 `--filex`。导出时可加 `--target <料号>` 核对构建目录。

`--netx` 从同一个官方发布包准备 NetX Duo、Addons、NetX Secure 和 NetX Crypto。以前只准备过核心协议栈的工作区需重新运行对应的 `fetch.py` 命令。通过 `WCH_NETX_ADDONS` 选用 `web`、`http`、`ftp` 或 `tftp` 时追加 `--filex`。仅使用相应的客户端时见[组件选择说明](../cmake/README.md#选择-netx-duo-示例与-addons)。

`python tools/fetch.py --target ch32h417qeu6 --ssh` 额外准备可选的 wolfSSH 与 wolfSSL，并同时准备 NetX Duo。只运行其他协议时无需选择该选项。凭据生成见[双核工具说明](dual/README.md)。

导出 FileX、LevelX 工程时，工具会使用 `.cache/filex.zip`、`.cache/levelx.zip` 核对相应的 `common/src` 清单。LevelX 根据所选示例使用 NOR 或 NAND 源文件并排除上游模拟器。缺文件时重新运行上表对应的依赖准备命令。如果多了文件，先把本地源码移出原厂目录，工具会保留原件并列出文件名。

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

按[根目录快速上手](../README.md#先跑起来)完成 CMake 配置。导出器交叉核对 `wch-target.json` 中的规范示例路径、`CMakeCache.txt` 中的选择及 `compile_commands.json` 的编译目标。旧版构建目录缺少 `example` 字段时，请先用当前源码重新配置。

[configs/](../configs/README.md) 按组件存放配置头，[soc/](../soc/README.md) 按芯片系列存放驱动。目录调整前导出的 MRS3 工程仍保留旧路径和排除项。请用原预设重新配置 CMake，再运行 `tools/mrs.py` 导出工程。

下面的命令导出双核 Release 工程。

```powershell
python tools/mrs.py build/examples/dual-release
```

执行完会在 `build/examples/dual-release/mrs3/` 下生成 `V3Only`、`V5Only`、`AMP` 三个独立目录，用 MRS3 打开对应目录里的 `.wvsln` 即可（`V5Only` 里也会同时带上 V3F 的引导工程 `v5f_boot`）。启动、链接等生成文件复制到 `Generated/`，源码和第三方依赖通过相对路径引用。移动工程时保留与仓库和依赖目录的相对位置。

导出其他示例时换用对应的构建目录，例如 `build/examples/dual-user` 或 `build/examples/dual-netx`。

- CH32V307RCT6 的 FileX 和 LevelX 示例按介质分开导出。片内 Flash 用 `python tools/mrs.py build/examples/single-levelx-v307-internal`，外部 SPI NOR 用 `python tools/mrs.py build/examples/single-levelx-v307-spi`。导出器核对 `WCH_LEVELX_MEDIA`、镜像清单、编译宏和实际驱动，只保留选中介质的源文件。更改 `WCH_STORAGE_MHZ` 后要重新配置、构建并导出。切换介质时请打开对应构建目录下的 `mrs3/ThreadX_CH32V307RCT6/ThreadX_CH32V307RCT6.wvproj`。保留片内卷时，烧录前还需确认工具只擦除程序占用的页，避免整片擦除。
- H417 USBFS 只导出 `V3Only`。CDC ACM 用 `python tools/mrs.py build/examples/dual-usbx-fs`，WinUSB 用 `python tools/mrs.py build/examples/dual-usbx-fs-winusb`。打开对应目录下的 `mrs3/V3Only/ThreadX_V3Only.wvsln`。导出器按 CMake 的实际配置选择快速中断入口。[Board/usbfs.c](../boards/dual/usbfs.c) 负责 P1 引脚和时钟，[SoC/usbfs_gap.c](../soc/ch32h4/usbfs_gap.c) 负责 TIM6 计时。用 CMake 产物烧录时选 `v3f.bin`。
- H417 USBHS 使用 P2，导出 `V3Only` 和 `V5Only` 两种独立运行模式。CDC ACM 用 `python tools/mrs.py build/examples/dual-usbx-hs`，连续回显用 `python tools/mrs.py build/examples/dual-usbx-hs-stream`，WinUSB 用 `python tools/mrs.py build/examples/dual-usbx-hs-winusb`。V5F 单核运行时打开 `mrs3/V5Only/ThreadX_V5Only.wvsln`，保留 V3F 引导工程和两核各自的 `Generated/layout.ld`。V5F 脚本把 `.usb_dma` 放在 USBHS 可访问的 SRAM 中，V3F 引导脚本检查堆栈与该区域是否重叠。使用 CMake 产物时，V3F 选 `v3f.bin`，V5F 选 `v5f_pair.bin`。
- `single-netx-crypto-v317` 和 `dual-netx-crypto` 只引入独立 Crypto 库，无需以太网。双核预设保留三种模式，AMP 由 V5F 运行 Crypto 示例。
- `dual-netx-http`、`dual-netx-https`、`dual-netx-mqtt`、`dual-netx-tls` 和 `dual-netx-ipv6` 导出 `V5Only`、`AMP`。网络示例在 V5F 上运行。导出器按需加入 FileX，TLS 工程使用[接收副本](../docs/netxduo.md#tls-连接关闭)，上游同名文件不重复编译。
- `dual-filex` 与 `dual-levelx` 的 RAM 示例导出 `V5Only`、`AMP`。H417 片内 NOR 配置只导出 `V5Only`，运行前先核对[存储分区](../boards/dual/README.md#片内-flash-存储分区)。

也可指定示例路径。下面分别导出 V317 全速 CDC 和 H417 的 HTTPS 服务端。

```powershell
cmake --preset single-usbx-v317-fs -DWCH_EXAMPLE=USBX/Device/CdcAcmEcho
python tools/mrs.py build/examples/single-usbx-v317-fs
cmake --preset dual-netx-https
python tools/mrs.py build/examples/dual-netx-https
```

当前 HTTPS、TLS 和 MQTTS 示例使用[示例内置测试凭据](../examples/NetX/common/nx_example_certs.h)，仅供本地验证。独立的[凭据工具](dual/README.md)不参与这些预设的构建。

使用已导出的工程时，请注意以下事项。

- 新增示例源文件、修改 Addons 列表、整数模式、定时器编号、[TraceX 追踪选项](../docs/tracex.md)或切换 Debug / Release 预设后，先确认 CMake 配置成功，再运行 `mrs.py` 重新导出，避免旧工程自动编译无关文件。
- [单核 USBX 预设](../cmake/single/README.md#usbx-设备)与 H417 共用 [USBX 示例集](../examples/USBX/README.md)。切换控制器或设备类后请重新配置并导出。导出时会按[控制器 IP](../ports/usbx/README.md)核对驱动文件和编译宏。V317 P4 高速 CDC ACM 回显启用空闲检测时另含 [TIM2 驱动](../soc/ch32v317/usbhs_gap.c)。X315 仅支持 P1 高速 CDC ACM 回显。CH585M 的 P1 全速、P4 高速和 CH592F 的全速工程共用 [TMR2 驱动](../soc/ch5xx/usb_gap_tmr2.c)。
- 运行 `python tools/mrs.py build/examples/single-usbx-ch592f-fs` 导出 CH592F 的全速 CDC ACM 工程。
- `WCH_USBX_PORT` 只接受 `HS` 或 `FS`。复合设备共用一个高速控制器，例如 `dual-usbx-composite` 使用 H417 P2。
- 仓库的自动化验证针对 CMake 产物。`mrs.py` 已验证工程导出，MRS3 图形界面里的编译、烧录和单步调试列在[适配计划](../ROADMAP.md)中。
