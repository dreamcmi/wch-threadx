<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 构建、校验、烧录和 MRS3 导出工具的使用说明。 -->

# 构建与烧录工具（`tools/`）

这一组脚本都在仓库根目录运行。基础环境需要 Windows、Python 3.10+、CMake 3.25+、Ninja 和 MounRiver Studio 3 自带的 WCH GCC 12 / OpenOCD。Python 依赖和 Ninja 可以一条命令装好：

```powershell
python -m pip install -r tools/requirements.txt
```

## 脚本一览

命令入口在本目录，具体实现分成 [H4 双核](dual/README.md)和[单核](single/README.md)。执行 `python tools/fetch.py --list-targets` 查看板型。`fetch.py` 支持 `--target ch592x` 按需准备，`--all` 准备全部依赖。校验、烧录和 MRS3 导出根据构建目录选板，传入 `--target` 时还会比对一次。

工具从 `wch-target.json`、`CMakeCache.txt` 和 `compile_commands.json` 核对板型与实际编译的源码。新构建使用 `image_format` 版本 1。校验和烧录前，工具还会将配置、编译宏 `WCH_IMAGE_ROLE` 与 ELF 加载段中的 [`wch_image_id`](../boards/image_id.h) 交叉核对，确认料号、运行核、模式和用途。切换示例或测试预设后，请重新构建，避免沿用旧的 ELF 和 BIN。

旧构建没有镜像身份字段时，工具按原有编译清单和符号核对。新镜像缺少身份版本会报错。要继续开发，请按原预设重新运行 CMake 配置和构建，再执行 `python tools/mrs.py <构建目录>`。导出工程会同时保留公共代码和所选的 `i/` 或 `e/`，无需手工添加另一套头文件路径。

| 文件 | 做什么的 |
| --- | --- |
| [target.py](target.py) | 读取板型与依赖，核对构建目录，选择系列实现 |
| [elf_image.py](elf_image.py) | 读取 ELF 段、符号和向量表，检查 ISA、ABI、版本和 BIN 实际内容 |
| [probe.py](probe.py) | 定位 OpenOCD，生成读内存指令，解析带地址的回读结果 |
| [requirements.txt](requirements.txt) | 锁定 `ninja`、`pyelftools`、`unicorn`、`pyserial` 的精确版本 |
| [fetch.py](fetch.py) | 按 [versions.cmake](../manifests/versions.cmake) 从官网下载原厂 EVT 和 ThreadX 压缩包到 `.cache/`，校验 SHA-256 和 Git 提交号，再解压需要的文件到 `third_party/`（发现本地篡改过原厂文件会拒绝覆盖） |
| [check.py](check.py) | 逐一核对本板的 ELF 和 BIN，全部通过后按布局生成组合镜像。`--check-only` 只读检查，要求所有组合文件已存在且内容正确 |
| [flash.py](flash.py) | 查看[烧录计划](#烧录预览与校验)或经 WCH-Link 校验、烧录。单核运行模式为 `single`，H4 为 `v3f`、`v5f`、`amp` |
| [mrs.py](mrs.py) | 读取构建目录里的 `compile_commands.json`，套用 EVT 的 `.wvproj` / `.wvsln` 模板，把本次编译真正用到的源码、头文件、宏定义和生成好的启动汇编/链接脚本打包导出成 MounRiver Studio 3 工程 |
| [evt_flash.py](evt_flash.py) | 备用烧录通道：把 [evt_load.c](dual/README.md) 编成 V3F 驻 RAM 下载程序，连同待烧镜像一起载入 SRAM 跑原厂 Flash 驱动写入。平时不用它，只有显式传 `--flash` 和 `--log` 才会执行 |

## 如果 MRS3 没装在默认目录

按本机实际安装位置设置环境变量。`WCH_MRS_ROOT` 指向包含 `SDK` 的 WCH 目录，用于 CH564、CH581M 模板和单核器件信息。

```powershell
$wch = 'C:\MounRiver\MounRiver_Studio3\resources\app\resources\win32\components\WCH'
$env:WCH_MRS_ROOT = $wch
$env:WCH_GCC_BIN = "$wch\Toolchain\RISC-V Embedded GCC12\bin"
$env:WCH_OPENOCD_BIN = "$wch\OpenOCD\OpenOCD\bin"
```

## 导出 MounRiver Studio 3（MRS3）工程

单核例程用 `python tools/mrs.py build/examples/ch592x-release`，工程在对应目录的 `mrs3/` 下，直接打开 `.wvproj`。导出器使用 CH32V006EVT-1.72 中可读的工程格式模板，初次使用时可能需要联网准备此包。型号、指令集、启动文件和源文件都来自真实目标。遇到本机器件库缺少精确料号的提示，先核实器件再调试。

先按[根目录快速上手](../README.md#先跑起来)完成一次 CMake 构建（拿到 `compile_commands.json` 和生成好的启动/链接文件），再执行：

```powershell
python tools/mrs.py build/examples/dual-release
```

执行完会在 `build/examples/dual-release/mrs3/` 下生成 `V3Only`、`V5Only`、`AMP` 三个独立目录，用 MRS3 打开对应目录里的 `.wvsln` 即可（`V5Only` 里也会同时带上 V3F 的引导工程 `v5f_boot`）。导出时所有路径都写成相对路径，不会把你本机绝对路径写死进去。

导出混合态示例时，把构建目录换成 `build/examples/dual-user`。导出本地 `WCH_USER_TESTS=ON` 回归时，单核工程和 H4 的四个内核工程都包含 `tests/common/ecall_regs.S`，并使用 `--wrap=wch_irq_dispatch` 和 `--wrap=wch_user_dispatch` 检查中断与 ECALL。普通示例和引导镜像不带这两个包装。

注意两点：

- 修改整数模式、定时器编号或切换 Debug / Release / 测试预设后，需要重新运行 `mrs.py` 导出。
- 仓库的自动化验证针对 CMake 产物。`mrs.py` 已验证工程导出，MRS3 图形界面里的编译、烧录和单步调试列在[适配计划](../ROADMAP.md)中。

## 烧录预览与校验

`--plan` 与 `--flash` 互斥。预览只读本地构建产物，不连接 WCH-Link，不创建日志目录。H4 还未生成组合 BIN 时，工具在内存中拼接并显示目标镜像的长度和 SHA-256。已有的组合 BIN 都要通过比对，出错时保留原文件。

```powershell
python tools/flash.py build/examples/dual-release amp --plan
```

去掉 `--plan` 会连接板子并校验现有固件，**校验通过后会复位运行**。确认可以覆盖板上固件后，才将 `--plan` 换成 `--flash`。每次 OpenOCD 连接都会先核对芯片 ID。

1. 仅 `--flash` 执行擦写，写完保持停核。
2. 独立连接校验完整镜像。单核用 `dump_image` 读回并逐字节比较，H4 用 `verify_image` 核对完整长度和校验结果。
3. 通过后另起连接核对芯片 ID，再执行 `reset run`。写入或校验失败时，工具不会下发启动命令。

## 烧录常见问题

- `flash.py` 调用 WCH 版 OpenOCD，单核用 `wch-riscv.cfg`，H4 用 `wch-dual-core.cfg`。运行前先关掉 MRS3 调试器、WCH-LinkUtility 或其他占用 WCH-Link 的软件。
- 写 Flash 时偶尔会看到 `Unsupported register (enum gdb_regno)(8)`。等独立校验和复位运行都成功后再采样。
- 若写入中断后只能识别 Link，先检查板子供电和调试线。由 WCH-LinkE 单独供电的板子，可以在 [WCH-LinkUtility 的 Target 菜单](https://www.wch.cn/uploads/file/20250122/1737510981191225.pdf#page=9)关掉接线对应的输出，等几秒再开回原来那一路。不要选擦除 Flash 的菜单项。重新连上后再写入并独立校验。
