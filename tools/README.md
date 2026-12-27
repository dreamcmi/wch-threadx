<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 依赖准备、MRS3 工程导出及原厂烧录说明。 -->

# 构建与工程导出工具（`tools/`）

在仓库根目录运行命令。使用 Windows、Python 3.10+、CMake 3.26+、Ninja 和 MounRiver Studio 3 自带的 WCH GCC 12。仓库内的 Python 脚本只用标准库，运行 `python -m pip install -r tools/requirements.txt` 可安装[指定版本的 Ninja](requirements.txt)。

## 常用命令

| 命令 | 用途 |
| --- | --- |
| [`python tools/fetch.py --target <料号>`](fetch.py) | 按[版本清单](../manifests/versions.cmake)核对 SHA-256 和 ThreadX 提交号，解压到 `third_party/`，遇到已修改的原厂文件会保留原件并报错 |
| [`python tools/fetch.py --target ch32v317wcu6 --filex`](fetch.py) | 准备 [FileX RAM 盘](../docs/filex.md)所需的文件系统、RAM 盘驱动和 Generic 端口 |
| [`python tools/fetch.py --target ch32v307vct6 --netx`](fetch.py) | 额外校验并准备 NetX Duo，用于 `single-netx` 预设 |
| [`python tools/fetch.py --target ch32v317wcu6 --netx`](fetch.py) | 准备 CH32V317WCU6 的 `single-netx-v317` 预设依赖，与 CH32V307VCT6 共用原厂包及 NetX Duo |
| [`python tools/fetch.py --target ch32h417qeu6 --netx`](fetch.py) | 准备 CH32H417QEU6 的 `dual-netx` 预设依赖（H417 原厂包、ThreadX 与 NetX Duo） |
| [`python tools/fetch.py --target ch32v317wcu6 --usbx`](fetch.py) | 准备 [USBX 单口和双口预设](../cmake/single/README.md#usbx-设备)使用的设备栈、设备类和 Generic 端口 |
| [`python tools/mrs.py <构建目录>`](mrs.py) | 读取 CMake 配置和编译清单，核对目标、源码和 ABI，导出单核或双核 MRS3 工程 |

用 `python tools/fetch.py --list-targets` 查看板型。省略料号时准备默认 H417 开发板，`--all` 准备所有板型的原厂包和 ThreadX。按需追加 `--filex`、`--netx` 或 `--usbx` 下载相应组件。导出时可加 `--target <料号>` 核对构建目录。

准备 FileX 依赖、配置构建目录和导出 MRS3 工程时，工具会按 `.cache/filex.zip` 核对 `common/src` 下的 C 文件清单。缺文件时重新运行 `python tools/fetch.py --target ch32v317wcu6 --filex`。如果多了文件，先把本地源码移出原厂目录，工具会保留原件并列出文件名。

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

按[根目录快速上手](../README.md#先跑起来)完成 CMake 配置即可导出。导出器用 `wch-target.json`、`CMakeCache.txt` 和 `compile_commands.json` 的 `output` 字段区分各编译目标，并复制生成的启动、链接等文件。以双核 Release 为例：

```powershell
python tools/mrs.py build/examples/dual-release
```

执行完会在 `build/examples/dual-release/mrs3/` 下生成 `V3Only`、`V5Only`、`AMP` 三个独立目录，用 MRS3 打开对应目录里的 `.wvsln` 即可（`V5Only` 里也会同时带上 V3F 的引导工程 `v5f_boot`）。导出时所有路径都写成相对路径，不会把你本机绝对路径写死进去。

导出混合态或 NetX Duo 示例时，把构建目录换成 `build/examples/dual-user` 或 `build/examples/dual-netx`。

使用已导出的工程时，请注意以下事项。

- 修改整数模式、定时器编号、[TraceX 追踪选项](../docs/tracex.md)或切换 Debug / Release 预设后，先确认 CMake 配置成功，再运行 `mrs.py` 重新导出。
- 旧工程可能自动扫描到新增的 USBX 示例和 V317 板级源文件。未定义 `WCH_USBX` 时，这些文件不引入 USBX 头文件，也不产生代码。使用 USBX 时，从对应的[单口预设](../cmake/single/README.md#usbx-设备)重新导出。双口预设需要两套不同的编译宏和静态库符号重命名，`mrs.py` 会拒绝导出，请直接使用 CMake 构建。
- 仓库的自动化验证针对 CMake 产物。`mrs.py` 已验证工程导出，MRS3 图形界面里的编译、烧录和单步调试列在[适配计划](../ROADMAP.md)中。
