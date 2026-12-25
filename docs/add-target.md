<!-- SPDX-License-Identifier: Apache-2.0
     @file add-target.md
     @brief 把新板接入依赖、构建、镜像校验和测试的顺序及接口。 -->

# 怎么接入一块新板

先看板上芯片的完整丝印，确认晶振、Flash 和 RAM 分区、调试口、串口。开发板商品名往往只写了系列。一个字母的差别就可能用到另一份启动文件或链接脚本。

**先判断能复用哪一层。** 同一芯片只换引脚和晶振，先改 `boards/<分组>/`，复用原有的系列、芯片和端口。同系列新增芯片时，再核对中断号、存储布局和启动流程。换内核时，先查通用寄存器数量、浮点能力、PFIC、硬件压栈、异常返回和调用约定。RV32E 用 `qingke/e/` 下的独立栈帧和切换汇编。

## 1. 登记板型和依赖

要补同系列的单核型号，先看[单核清单](single.md)。`targets` 允许直接填目标对象，也可以引用 `profiles` 里的配置名。内核、Flash、RAM、型号宏、SDK 和启动文件都一致时才共用配置。多种容量共用一个 EVT 时，仍按具体芯片核对定时器和分区。

单核通用板不操作引脚，默认复用 `boards/single/`、`soc/single/` 和 `single-debug`、`single-release`。给新 SDK 加一条 [devices.json](../soc/single/devices.json) 记录，按 [device.py](../tools/single/device.py) 选择启动文件和时基。核对识别寄存器后再补 [chip_ids.json](../soc/single/chip_ids.json)，未核实的料号只能离线构建。

用现有的 H417 走一遍，可以看到每层从哪里取值。

| [登记表](../manifests/targets.json)中的值 | 使用位置 |
| --- | --- |
| 板型键 `ch32h417qeu6` | `WCH_TARGET` 和 `--target` 的值。所有编译单元用 `WCH_BOARD_ID` 记录完整型号 |
| `series = dual` | 按芯片核数分组。`boards/`、`soc/`、`configs/`、`examples/`、`cmake/`、`tools/` 和各测试目录都使用同一个分组名 |
| `soc = ch32h417` | 记录实际芯片系列。H4 的节拍、向量和核间通信放在 [soc/dual/](../soc/dual/README.md) |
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

这里和下文的 `<分组>` 只看芯片有几个核。单核芯片选 `single`，双核芯片选 `dual`，H4 只跑 V3F 时仍选 `dual`。先看 [CMakePresets.json](../CMakePresets.json) 里的现有预设，用 `-DWCH_TARGET=完整料号` 指定目标，用 `-B` 给每个料号单独指定构建目录。只有需要额外选项时再加预设。两块板不能共用一份 CMake 缓存。

1. `cmake/<分组>/target.cmake` 处理芯片选项和合法性检查。先确认原厂复位入口和节拍来源。优先用空闲的基础定时器，保留宏和 CMake 覆盖项。
2. `cmake/<分组>/images.cmake` 选择启动汇编、链接脚本和 EVT 源文件。优先使用 [公共路径变量](../cmake/dependencies.cmake)，例如 `WCH_BOARD_DIR`、`WCH_SOC_DIR`。需要调整原厂脚本时先核对替换位置，再把副本写入构建目录。
3. 每个 ELF 创建同名可执行目标和 `<镜像名>_evt` 对象库，二者链接 `abi`。将目标的 `LINK_DEPENDS` 设为对应的链接脚本，并传入链接选项 `-T`。让普通示例、本地自检、用户态回归和官方用例只选一个入口。
4. 用 [wch_register_image](../cmake/threadx.cmake) 登记。单核示例调用 `wch_register_image(single threadx)`。引导程序传空字符串。H417 的 `v5f_boot` 负责唤醒从核，所以它参加镜像校验，跳过内核用例。
5. `tests/cmake/<分组>/options.cmake` 声明专用选项，指定官方测试栈和控制区大小。开启本地回归时加载同目录的 `firmware.cmake`。官方回归复用已登记镜像的板级源文件、链接脚本和内核库，记得在这个分支接入本板的 `control.c`。控制线程专用的链接选项放进 `WCH_TEST_CONTROL_LINK_OPTIONS`，例如 H417 要包装节拍中断。每个镜像额外保留的符号放入目标属性 `WCH_TEST_LINK_OPTIONS`。

第一次配置完，打开构建目录的 `wch-target.json` 看一下。所有目标都要出现在 `images`，运行 ThreadX 的目标还要出现在 `kernels`。默认 M 态先跑通首次调度、阻塞与唤醒、外设抢占，再开浮点优化、M/U 或多核。

## 3. 给工具提供独立的检查依据

在 `tools/<分组>/` 放芯片实现。不要从待测 ELF 反推出正确的 RAM 上界和中断号，应从数据手册、原厂启动文件和已确认的芯片分区取值。

| 模块 | 接口与检查重点 |
| --- | --- |
| [layout.py](../tools/dual/layout.py) | `IMAGES` 按构建顺序列出所有镜像，`KERNELS` 列出带内核的镜像。`MODES` 指明每种模式采样哪些核，`BINS` 指明烧录哪个文件。无需组合时 `COMBINED = {}` |
| [image.py](../tools/dual/image.py) | 实现 `Image(directory, name, *, build=None, target=None)` 和 `verify()`。共用 [ElfImage](../tools/elf_image.py) 读段和符号，逐项核对入口、ABI、实际加载地址、向量、栈、堆及版本串 |
| [flash.py](../tools/dual/flash.py) | 提供 `Board(directory, mode, log)` 和 `program(flash)`。检查芯片 ID、写入地址与容量，写入后另起连接回读。无 `--flash` 时禁止写入 |
| [mrs.py](../tools/dual/mrs.py) | 实现 `generate(directory, board)`，按目标选择器件信息，核对实际编译单元、宏、启动文件和链接脚本。[单核导出](../tools/single/mrs.py)只复用可读的工程格式模板 |

需要备用 RAM 下载通道时，再为该系列提供 `evt_flash.py`。H417 的下载地址和保护位规则只适用于本板。

## 4. 把测试接到原来的命令上

下面的步骤需要本地测试套件。板端程序放 `tests/<分组>/`，电脑端在 `tests/scripts/targets/<分组>/` 加实现，参考 `tests/scripts/targets/dual/README.md`。

- `verify.py` 给出 `verify(run, matrix)` 和 `upstream(run)`。支持 M/U 的目标再提供 `user_modes(run)` 和 `user_upstream(run)`。使用 `tests/scripts/runner.py` 的 `Runner` 配置、构建、校验和运行专项脚本。无硬件支持的配置要明确提示原因。
- `sim.py` 负责本芯片的内存映射、复位路径和中断注入。可复用 `tests/scripts/rv32.py`。官方回归调用 `Machine.interrupt_tick()` 注入节拍。`regression_memory()` 按本板链接脚本核对内存，返回应用区首地址、上界和控制线程预留空间之后的用例起点。`regression_options()` 返回要写到结果里的配置字典，无额外字段时返回 `{}`。
- 板测、串口和重放模块各自提供 `main(target, argv)`。使用构建目录时须核对目标，采样前校验实际烧录文件。没有板测数据时如实标为待测。
- 稳定后把固件摘要和对应实板证据另存到 `tests/results/<分组>/`。能对上过去的 BIN 只能证明固件字节一致，新硬件仍要单独验收。

以下命令以现有板为例，换板时同步替换预设、目录和目标名。

```powershell
cmake --preset dual-release
cmake --build --preset dual-release
python tools/check.py build/examples/dual-release --target ch32h417qeu6
python tools/mrs.py build/examples/dual-release
# 仅在装有本地测试套件时执行
python tests/scripts/verify.py --target ch32h417qeu6 --matrix
```

每种内核方案至少选一块代表板做[实板回归](../ROADMAP.md#第一阶段验收标准)。验收记录里分开写明编译、仿真、上板和 MRS3 图形界面验证结果。
