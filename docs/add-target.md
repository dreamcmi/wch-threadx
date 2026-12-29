<!-- SPDX-License-Identifier: Apache-2.0
     @file add-target.md
     @brief 把新板接入依赖、构建、镜像校验和工程导出的顺序及接口。 -->

# 怎么接入一块新板

先看板上芯片的完整丝印，确认晶振、Flash 和 RAM 分区、调试口、串口。开发板商品名往往只写了系列。一个字母的差别就可能用到另一份启动文件或链接脚本。

**先判断能复用哪一层。** 同一芯片只换引脚和晶振，先改 `boards/<分组>/`，复用原有的系列、芯片和端口。同系列新增芯片时，再核对中断号、存储布局和启动流程。换内核时，先查通用寄存器数量、浮点能力、PFIC、硬件压栈、异常返回和调用约定。RV32E 用 `qingke/e/` 下的独立栈帧和切换汇编。

## 1. 登记板型和依赖

要补同系列的单核型号，先看[ThreadX 内核支持表](threadx.md#适配情况)。`targets` 允许直接填目标对象，也可以引用 `profiles` 里的配置名。内核、Flash、RAM、型号宏、SDK 和启动文件都一致时才共用配置。多种容量共用一个 EVT 时，仍按具体芯片核对定时器和分区。

单核通用板不操作引脚。默认沿用 `boards/single/` 的板级代码、[soc/common/](../soc/common/README.md) 的节拍和中断向量，以及 `single-debug`、`single-release` 两个预设。接入新 SDK 时，在 [devices.json](../soc/common/devices.json) 中补一条记录，再到 [prepare.py](../tools/single/prepare.py) 核对启动文件、内存分区和可用时基。

用现有的 H417 走一遍，可以看到每层从哪里取值。

| [登记表](../manifests/targets.json)中的值 | 使用位置 |
| --- | --- |
| 板型键 `ch32h417qeu6` | `WCH_TARGET` 和 `--target` 的值。所有编译单元用 `WCH_BOARD_ID` 记录完整型号 |
| `series = dual` | 按芯片核数选择 `boards/dual/`、`cmake/dual/` 和 `dual-*` 预设 |
| `soc = ch32h417` | 记录实际芯片系列。H4 的节拍、向量和核间通信放在 [soc/ch32h4/](../soc/ch32h4/README.md) |
| `port = qingke` | [公共端口](../ports/threadx/qingke/README.md)和[构建入口](../cmake/ports/qingke.cmake) |
| `sdk = H417` | [版本清单](../manifests/versions.cmake)里的 `WCH_H417_*`，多个板可以指向同一个 EVT |
| `gcc = 12` | 从 MRS3 选择 WCH GCC 12，构建时再核对一次主版本 |

新系列先从沁恒官网取包，记录带版本的 `LABEL`、`DATE`、`URL` 和 `SHA`。打开 ZIP，按实际名字填写 `ROOT` 和 `INCLUDE`。比如 H417 原厂文件在 `EVT/EXAM/` 下，启动文件在 `SRC/`，系统初始化和 MRS3 模板则取自 GPIO 例程。换系列要重新查一遍。

```powershell
python tools/fetch.py --list-targets
python tools/fetch.py --target ch32h417qeu6
```

## 2. 先让默认的 M 态能启动

在系列配置里定好 `WCH_MARCH` 和 `WCH_MABI`。青稞目标统一登记 `port = qingke`。`ilp32`、`ilp32f` 选 `i/`，`ilp32e` 选 `e/`。检查 `compile_commands.json`，同一个镜像的 C 和汇编只能用同一套 `frame.h` 和 `context.S`。V2A、V2C 还要保留 `WCH_COMPACT_TICK=ON`。

这里和下文的 `<分组>` 只看芯片有几个核。单核芯片选 `single`，双核芯片选 `dual`，H4 只跑 V3F 时仍选 `dual`。[配置头](../configs/README.md)和[示例](../examples/README.md)按组件组织。

先看 [CMakePresets.json](../CMakePresets.json) 里的现有预设，用 `-DWCH_TARGET=完整料号` 指定目标，用 `-B` 给每个料号单独指定构建目录。只有需要额外选项时再加预设。两块板不能共用一份 CMake 缓存。

1. `cmake/<分组>/target.cmake` 处理芯片选项和合法性检查。先确认原厂复位入口和节拍来源。默认使用 SysTick 提供 1 kHz 节拍，保留宏和 CMake 选项以切换到空闲的 TIM/TMR。使用 SysTick 时，内核启动后禁止调用原厂 `Delay_Init`、`Delay_Us` 和 `Delay_Ms`。
2. `cmake/<分组>/images.cmake` 选择启动汇编、链接脚本和 EVT 源文件。优先使用 [公共路径变量](../cmake/dependencies.cmake)。`WCH_BOARD_DIR` 指向板级目录，`WCH_CONFIG_DIR` 指向 `configs/`。`WCH_SOC_ROOT` 指向 `soc/`，`WCH_SOC_DIR` 在单核目标上指向 `soc/common/`，在 H4 上指向 `soc/ch32h4/`。需要调整原厂脚本时先核对替换位置，再把副本写入构建目录。
3. 每个 ELF 创建同名可执行目标和 `<镜像名>_evt` 对象库，二者链接 `abi`。通过 `abi` 给内核、中间件和应用统一传入芯片配置宏。H4 定义 `WCH_SOC_CH32H4`，其他芯片用 `WCH_RAM_KB` 指定 RAM 容量（KiB）。将目标的 `LINK_DEPENDS` 设为对应的链接脚本，并传入链接选项 `-T`。每个运行 ThreadX 的镜像只链接一个 `tx_application_define()`。
4. 用 [wch_register_image](../cmake/threadx.cmake) 登记镜像。[单核构建](../cmake/single/images.cmake)调用 `wch_register_image(single threadx "${WCH_EXAMPLE_ROLE}")`，第三个参数是[由示例路径生成的镜像角色标识](../cmake/examples.cmake)。H417 的 `v5f_boot` 只负责唤醒从核，内核名和角色标识都传空字符串。登记函数会将它的角色设为 `boot`，该镜像仍需校验。

第一次配置完，打开构建目录的 `wch-target.json` 看一下。所有目标都要出现在 `images`，运行 ThreadX 的目标还要出现在 `kernels`。默认 M 态先跑通首次调度、阻塞与唤醒、外设抢占，再开浮点优化、M/U 或多核。

## 3. 准备烧录镜像和移植验收

单核构建直接生成 `single.bin`。双核芯片需要合并镜像时，参考 [H4 构建规则](../cmake/dual/images.cmake)和[双核说明](threadx.md#6-双核-h417-和排错速查)，按新芯片的启动核和分区安排每份 BIN 的 Flash 偏移。

在仓库外的移植验收工具中补齐新目标的检查。根据数据手册、原厂启动文件和已确认的芯片分区确定 RAM 上界和中断号，不能从待测 ELF 反推。逐个核对 ELF 的入口、ABI、加载地址、向量、栈、堆和版本串，逐段比对 BIN，再检查组合镜像的偏移和填充。

为新系列写清原厂工具需要选择的完整料号、镜像文件及程序区偏移。实板验证前核对芯片 ID、容量和分区，写入后独立回读校验。参见[用原厂工具烧录](../tools/README.md#用原厂工具烧录)。

## 4. 验证构建和工程导出

以下命令以现有板为例，换板时同步替换预设、目录和目标名。导出时，[mrs.py](../tools/mrs.py) 按构建清单选择工程模板。新增型号要核对器件、编译单元、ABI、宏、启动文件和链接脚本。

```powershell
cmake --preset dual-release
cmake --build --preset dual-release
python tools/mrs.py build/examples/dual-release --target ch32h417qeu6
```

每种内核方案至少选一块代表板做[实板回归](../ROADMAP.md#第一阶段验收标准)。验收记录里分开写明编译、仿真、上板和 MRS3 图形界面验证结果。
