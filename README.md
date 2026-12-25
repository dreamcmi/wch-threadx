<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief WCH 青稞内核上的 ThreadX 示例、构建和资料入口。 -->

# WCH RISC-V 上的 ThreadX

这是针对沁恒（WCH）青稞 RISC-V 单片机的 Eclipse ThreadX 移植工程。

CH32H417QEU6 官方开发板已有上板记录。[其他 H4 封装](boards/dual/README.md)支持 CH32H415REU6、CH32H416RDU6、CH32H417MEU6 和 CH32H417WEU6，默认关闭串口，目前只做了离线验证。

H4 支持三种运行模式。

- V3F 单核：只在 V3F（100 MHz）上运行 ThreadX，不唤醒 V5F。
- V5F 单核：V3F 配完时钟并唤醒 V5F 后休眠，ThreadX 运行在 V5F（400 MHz）上。
- 双核 AMP：V3F 和 V5F 各自运行一套独立的 ThreadX，通过片上 IPC 和 HSEM1 互相发送递增序号握手。

默认示例在 [examples/dual/app.c](examples/dual/app.c)：一个 10 ms 软件定时器释放信号量，计数线程收到后把计数写入队列，更高优先级的打印线程取出消息，每满 1 秒从串口打印一次计数（AMP 模式下同时打印收到的对端序号）。移植底层细节见[移植详解](docs/porting.md)。

## 先跑起来

H4 的 V3F 单核、V5F 单核和 AMP 都从 `dual/` 构建。原来的 `h417-*` 预设仍能用，首次切换目录后请重新配置、构建并导出 MRS 3 工程。

以下命令都在仓库根目录执行。环境要求如下：

- Windows 与 CMake 3.25 或更新版本
- Python 3.10 或更新版本
- MounRiver Studio 3 自带的 WCH GCC 12（如果未装在默认目录，按[工具说明](tools/README.md)配置 `WCH_GCC_BIN` 和 `WCH_OPENOCD_BIN`）

```powershell
# 1. 装 Python 依赖（包含 Ninja、ELF 解析、Unicorn 仿真和串口库）
python -m pip install -r tools/requirements.txt

# 2. 自动下载并校验原厂 EVT 和 ThreadX 源码到 third_party/
python tools/fetch.py

# 3. 配置并编译 Release 示例（生成 5 个 ELF）
cmake --preset dual-release
cmake --build --preset dual-release

# 4. 校验 ELF 的向量表、ABI、内存边界，并拼出双核组合 BIN
python tools/check.py build/examples/dual-release
```

`fetch.py` 会从[沁恒官网](https://www.wch.cn/downloads/CH32H417EVT_ZIP.html)下载 `CH32H417EVT-1.81`，从 [Eclipse ThreadX](https://github.com/eclipse-threadx/threadx/tree/v6.5.2.202603b_rel) 下载 `v6.5.2.202603b_rel`。版本号和 SHA-256 锁定在 [manifests/versions.cmake](manifests/versions.cmake) 中，构建过程不改动原厂目录文件。

用 `python tools/fetch.py --list-targets` 查看已登记的板型。默认板型是 `ch32h417qeu6`，原来的命令可以照用。预设会写入 `WCH_TARGET`，后续校验、烧录和导出根据构建目录里的 `wch-target.json` 选择实现。给另一块板建工程时请换一个构建目录。

### 烧录到开发板

`check.py` 运行后会生成可直接烧录的 BIN（烧录偏移均为 Flash `0x0`）：

| 运行模式 | 烧录 BIN | `flash.py` 模式参数 | 串口输出核 |
| --- | --- | --- | --- |
| V3F 单核 | `v3f.bin` | `v3f` | V3F |
| V5F 单核 | `v5f_pair.bin`（含 V3F 引导 + V5F 镜像） | `v5f` | V5F |
| 双核 AMP | `amp_pair.bin`（含 V3F + V5F 两套镜像） | `amp` | V3F（同时打印 V5F 应答序号） |

接好 WCH-Link，下面命令会烧录并运行 AMP 双核示例（带上 `--flash` 才会擦写 Flash，去掉 `--flash` 仅校验板内固件并复位）：

```powershell
python tools/flash.py build/examples/dual-release amp --flash
```

串口输出走 USART2（PA2 发送），将 PA2 接到串口模块的 RX 并共地，波特率 115200、8N1。看到每秒加一的输出即运行正常（第一列 `3` 或 `5` 表示输出核，最后一列为 8 位十六进制数）：

```text
3 count 00000001
3 peer 00000032
3 count 00000002
3 peer 00000064
```

### 不接开发板时怎么检查

按上面的步骤编译并生成组合镜像后，可以只读复核 ELF、BIN、向量表和内存布局。检查过程不连接调试器。

```powershell
python tools/check.py build/examples/dual-release --check-only
```

如果需要导出为 MounRiver Studio 3 工程（`.wvsln` / `.wvproj`）用于浏览或单步调试，运行 `python tools/mrs.py build/examples/dual-release`，详见[工具说明](tools/README.md)。

## 试一下 M/U 混合运行

默认构建全部运行在 M 态。要让计数线程运行在 U 态并用 PMP 限制其内存访问范围，单独构建下面的预设：

```powershell
cmake --preset dual-user
cmake --build --preset dual-user
python tools/check.py build/examples/dual-user
python tools/flash.py build/examples/dual-user amp --flash
```

最后一行会覆盖板上固件。单核测试时把 `amp` 换成 `v3f` 或 `v5f`。串口出现 `M/U PMP 00000001` 后会每秒输出一次 `count`，AMP 模式下还会输出 `peer`。

该预设打开 `WCH_USER_MODE` 和 `WCH_PMP`（两项默认关闭）。只开 `WCH_USER_MODE` 可以切换特权级，但没有硬件内存隔离。编写自己的用户线程前，可以先看[示例说明](examples/dual/README.md)和[系统调用与内存范围](docs/user-mode.md)。

混合态默认启用快速 ECALL，传入 `-DWCH_FAST_ECALL=OFF` 可切回完整现场保存，不影响纯 M 示例。

如果想在自己的 ELF 上打断点，完整跟一遍用户线程等信号量时的换栈、阻塞与恢复过程，可以看 [M/U 移植教程](docs/user-mode-porting.md)。

## CMake 预设和常用开关

根目录 [CMakePresets.json](CMakePresets.json) 为不同用途划分了独立构建目录。

| 预设名 | 构建目录 | 用途 |
| --- | --- | --- |
| `dual-debug` | `build/examples/dual-debug` | 带调试信息的示例固件 |
| `dual-release` | `build/examples/dual-release` | 优化后的示例固件（日常验证推荐） |
| `dual-user` | `build/examples/dual-user` | M/U 混合运行，计数线程在 U 态，启用 PMP |

示例可独立构建。板端测试、采集脚本和实测数据单独保留，当前版本不包含 `tests/`。装有本地测试套件时，`CMakeUserPresets.json` 会提供额外的回归和计时预设。

常用的两个定制选项：

- 切到纯整数模式（关闭硬件浮点，减小栈帧并提速）：传入 `-DWCH_INTEGER_ONLY=ON`，建议用 `-B build/examples/integer` 单独输出目录。
- 更换系统节拍定时器（默认 V3F 用 TIM6，V5F 用 TIM7）：修改 [configs/dual/wch_timers.h](configs/dual/wch_timers.h)，或在配置时传 `-DWCH_V3F_TIM=.. -DWCH_V5F_TIM=..`（支持 TIM2～TIM7，两核不能重复）。

其余开关（快速切换、内联临界区、C 库堆大小、合并节拍等）见[移植说明的开关表](docs/porting.md#常用-cmake-开关速查)。

## 目录结构

| 目录 | 内容 |
| --- | --- |
| [docs](docs/README.md) | ThreadX 移植教程、M/U 接口与故障排查 |
| [examples](examples/README.md) | 可直接运行的示例应用 |
| [boards](boards/README.md) | 开发板 `main` 启动引导、时钟和串口初始化、故障现场记录 |
| [soc](soc/README.md) | 芯片级代码：TIM 节拍、中断向量绑定、双核 IPC/HSEM 通信 |
| [ports](ports/README.md) | ThreadX 青稞端口：栈帧布局、汇编上下文切换和调度分发 |
| [configs](configs/README.md) | ThreadX 用户配置（`tx_user.h`）和默认节拍定时器选择 |
| [cmake](cmake/README.md)、[manifests](manifests/README.md) | 板型登记、工具链选择、各系列镜像规则和依赖版本 |
| [tools](tools/README.md) | 依赖拉取、镜像校验、WCH-Link 烧录、备用 RAM 下载、MRS3 导出 |

要接入另一块板，先看[新增目标的方法](docs/add-target.md)。后续芯片、内核验收标准和组件接入顺序见[适配计划](ROADMAP.md)。

另外三个目录为自动生成，不需要手动修改：`build/` 存放构建产物，`third_party/` 存放 `fetch.py` 解压出的原厂代码，`.cache/` 存放下载缓存。

## 许可说明

仓库自研代码使用 [Apache-2.0](LICENSE) 协议，源码文件头均带 SPDX 标注。`third_party/` 中的 Eclipse ThreadX、沁恒 EVT 及其他第三方包沿用各自原始许可。
