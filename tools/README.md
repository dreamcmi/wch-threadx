<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 构建、校验、烧录和 MRS3 导出工具的使用说明。 -->

# 构建与烧录工具（`tools/`）

这一组脚本都在仓库根目录运行。基础环境需要 Windows、Python 3.10+、CMake 3.25+、Ninja 和 MounRiver Studio 3 自带的 WCH GCC 12 / OpenOCD。Python 依赖和 Ninja 可以一条命令装好：

```powershell
python -m pip install -r tools/requirements.txt
```

## 脚本一览

命令入口在本目录，[H417 专用代码](h417/README.md)放在 `h417/`。执行 `python tools/fetch.py --list-targets` 查看板型。`fetch.py` 和回归脚本可以显式传 `--target ch32h417qeu6`。校验、烧录和 MRS3 导出根据构建目录选板，传入 `--target` 时还会比对一次。

新构建一起核对 `wch-target.json`、`CMakeCache.txt` 和 `compile_commands.json` 里实际使用的板级源码。拆分前的工程没有前两处板型标记，工具会从编译清单中的板级文件、芯片路径和 EVT 版本判断。遇到冲突请另建空目录，别手改生成的清单。

| 文件 | 做什么的 |
| --- | --- |
| [target.py](target.py) | 读取板型与依赖，核对构建目录，选择系列实现 |
| [elf_image.py](elf_image.py) | 读取 ELF 段、符号和向量表，检查 ISA、ABI、版本和 BIN 实际内容 |
| [probe.py](probe.py) | 定位 OpenOCD，生成读内存指令，解析带地址的回读结果 |
| [requirements.txt](requirements.txt) | 锁定 `ninja`、`pyelftools`、`unicorn`、`pyserial` 的精确版本 |
| [fetch.py](fetch.py) | 按 [versions.cmake](../manifests/versions.cmake) 从官网下载原厂 EVT 和 ThreadX 压缩包到 `.cache/`，校验 SHA-256 和 Git 提交号，再解压需要的文件到 `third_party/`（发现本地篡改过原厂文件会拒绝覆盖） |
| [check.py](check.py) | 逐一核对本板的 ELF 和 BIN，全部通过后按布局生成组合镜像。传 `--check-only` 时只读核对已有的组合文件 |
| [flash.py](flash.py) | 通过 WCH-Link + OpenOCD 烧录和校验固件。连上后先读 `0x1FFFF704` 确认芯片 ID 是 `0x4170051D`（CH32H417），只有带 `--flash` 才真的擦写，写完后用独立连接跑 `verify_image` 回读确认，最后复位释放双核 |
| [mrs.py](mrs.py) | 读取构建目录里的 `compile_commands.json`，套用 EVT 的 `.wvproj` / `.wvsln` 模板，把本次编译真正用到的源码、头文件、宏定义和生成好的启动汇编/链接脚本打包导出成 MounRiver Studio 3 工程 |
| [evt_flash.py](evt_flash.py) | 备用烧录通道：把 [evt_load.c](h417/README.md) 编成 V3F 驻 RAM 下载程序，连同待烧镜像一起载入 SRAM 跑原厂 Flash 驱动写入。平时不用它，只有显式传 `--flash` 和 `--log` 才会执行 |

## 如果 MRS3 没装在默认目录

按本机实际安装位置设置这两个环境变量即可（PowerShell 示例）：

```powershell
$wch = 'C:\MounRiver\MounRiver_Studio3\resources\app\resources\win32\components\WCH'
$env:WCH_GCC_BIN = "$wch\Toolchain\RISC-V Embedded GCC12\bin"
$env:WCH_OPENOCD_BIN = "$wch\OpenOCD\OpenOCD\bin"
```

## 导出 MounRiver Studio 3（MRS3）工程

先按[根目录快速上手](../README.md#先跑起来)完成一次 CMake 构建（拿到 `compile_commands.json` 和生成好的启动/链接文件），再执行：

```powershell
python tools/mrs.py build/examples/h417-release
```

执行完会在 `build/examples/h417-release/mrs3/` 下生成 `V3Only`、`V5Only`、`AMP` 三个独立目录，用 MRS3 打开对应目录里的 `.wvsln` 即可（`V5Only` 里也会同时带上 V3F 的引导工程 `v5f_boot`）。导出时所有路径都写成相对路径，不会把你本机绝对路径写死进去。

导出混合态示例时，把构建目录换成 `build/examples/h417-user`。使用本地测试套件导出用户态回归时，脚本会给四个带内核的镜像加入测试专用的中断和 ECALL 包装参数。示例和引导镜像不带这些包装。

注意两点：

- 修改整数模式、定时器编号或切换 Debug / Release / 测试预设后，需要重新运行 `mrs.py` 导出。
- 仓库的自动化验证针对 CMake 产物。`mrs.py` 已验证工程导出，MRS3 图形界面里的编译、烧录和单步调试列在[适配计划](../ROADMAP.md)中。

## 烧录常见问题

- `flash.py` 调用的是 WCH 版 OpenOCD 和 `wch-dual-core.cfg`，运行前先关掉 MRS3 调试器、WCH-LinkUtility 或其他占用 WCH-Link 的软件。
- 写 Flash 时偶尔会看到 `Unsupported register (enum gdb_regno)(8)`。要等独立连接再次读到正确的芯片 ID，且 `verify_image` 校验完整镜像通过后，才能开始采样。
- 若写入中断后只能识别 Link，先检查板子供电和调试线。由 WCH-LinkE 单独供电的板子，可以在 [WCH-LinkUtility 的 Target 菜单](https://www.wch.cn/uploads/file/20250122/1737510981191225.pdf#page=9)关掉接线对应的输出，等几秒再开回原来那一路。不要选擦除 Flash 的菜单项。重新连上后再写入并独立校验。
- 想确认当前板子上是不是已经烧了对应固件，又不想擦写 Flash，直接跑 `python tools/flash.py build/examples/h417-release amp`（不带 `--flash`），工具会做校验然后复位板子。
