<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX 等时测试工程的构建、上板和结果检查。 -->

# USBX 等时传输测试

用 Windows 电脑检查 USBX 设备的等时收发。板端直接编译 [USBX 设备示例](../../examples/USBX/README.md)，上位机负责收发、比对和保存每轮结果。换板时重新选择目标和设备口即可。

| 测试名 | 板端示例 | 上位机检查什么 |
| --- | --- | --- |
| `loopback` | [IsoLoopback](../../examples/USBX/Device/IsoLoopback/README.md) | 通过 WinUSB 发送 64 个 64 字节包，逐包比对内容、状态和顺序。前后共预留 32 个空包 |
| `audio` | [Audio](../../examples/USBX/Device/Audio/README.md) | 用 WASAPI 独占读取 16 kHz、16 位、单声道 PCM。逐点检查 1 kHz 正弦波、采样位置和中断标志 |
| `video` | [Video](../../examples/USBX/Device/Video/README.md) | 用 Media Foundation 读取 160×120 YUY2 灰度条。检查帧长、每个字节、帧率和时间戳 |

音频和画面都由固件生成。测试程序只打开对应示例的 USB 设备，不使用电脑的默认麦克风或摄像头。

## 准备上位机

下面的命令从仓库根目录在 PowerShell 中执行。使用 Windows x64 和 Python 3.10 或更新版本。Python 部分只用标准库。单独测回显可以跳过音视频程序的编译。

测音频或视频时，安装 CMake 3.26 或更新版本，以及 Visual Studio 的“使用 C++ 的桌面开发”和 Windows SDK。首次使用或修改 [C++ 源码](../../examples/USBX/host/iso_media.cpp) 后执行以下命令。

```powershell
$iso = "tests/usbx/iso.py"
python $iso build
python $iso selftest
```

`build` 编译并运行 CTest，将程序放到 `build/tests/usbx/bin/`。`selftest` 使用合成数据检查上位机和测试脚本，可以在未接板时运行。

## 选择目标并生成固件

已烧好仓库里的相应示例时，可直接[连接设备并测试](#连接设备并测试)。编译固件需要 Ninja 和[工程使用的交叉编译工具链](../../README.md#先跑起来)。

```powershell
$iso = "tests/usbx/iso.py"
python $iso targets
```

每行左侧为完整目标名，右侧为可用的控制器。先查开发板原理图和[设备口引脚表](../../ports/usbx/README.md#等时传输)，确认使用的 USB 插座接到哪个控制器。

| `--port` | 选择的控制器 | 正常连接时传给测试命令的速率 |
| --- | --- | --- |
| `fs`、`fs2` | 第一、第二个 USBFS | `fs` |
| `usbd` | 独立 USBD | `fs` |
| `hs`、`hs2` | 第一、第二个 USBHS | `hs` |

先构建一个示例。按提示输入 `targets` 列出的目标名和其中一个端口名。

```powershell
$part = Read-Host "目标名"
$port = Read-Host "控制器名"
$case = "audio"
python tools/fetch.py --target $part --usbx
python $iso firmware --target $part --port $port --case $case
python $iso verify --target $part --port $port --case $case
```

- `--case` 可换成 `loopback` 或 `video`。省略 `--case` 会依次处理三个示例，省略 `--port` 会处理该目标的所有可选控制器。`--jobs` 指定并行编译数，默认 8。
- `firmware` 将各组合放在 `build/examples/usbx-iso-<目标>-<控制器>-<示例>/`，校验通过后打印要烧录的 BIN 完整路径、大小和 SHA-256。同目录的 `iso-manifest.json` 记录构建配置和文件摘要。`verify` 只复核已有文件，参数范围应与已构建的组合一致。
- 用[原厂工具](../../tools/README.md#用原厂工具烧录)写入该行打印的 BIN，按板级说明回读校验。调试口与设备口共用引脚时，先断开设备线，烧录、校验并停止调试后再切换到设备口。脚本不自动烧录。

## 连接设备并测试

一次只接一块运行同一示例的板。接好设备口并复位，等 Windows 完成首次驱动安装。关闭占用该设备的录音或相机软件。测音频时保持示例默认音量 −2 dB，取消静音。

以下命令测高速 Audio。把 `$case` 改成板上实际运行的示例名，把 `$speed` 改成要验证的 `fs` 或 `hs`。同一块板的多次测试使用同一个 `$out`，换板时改用新目录。

```powershell
$iso = "tests/usbx/iso.py"
$case = "audio"
$speed = "hs"
$out = "build/board/usbx/board-a"
python $iso probe $case $speed --wait 15
python $iso test $case $speed --profile smoke --out $out
```

`probe` 只读取 USB 设备身份、实际总线速率、上游集线器和等时端点。`test` 会自动执行相同检查。速率不符时先检查线缆、插座和集线器。要专门测高速口回落到全速的情况，使用 `fs`。视频按实际端点检查 1、5 或 15 fps。

| `--profile` | 回显 | 音频 | 视频 |
| --- | --- | --- | --- |
| `smoke`，默认 | 3 轮，每轮 64 包 | 3 轮，每轮 1 秒 | 3 轮，每轮 10 帧 |
| `standard` | 10 轮，每轮 64 包 | 10 轮，合计 368 秒 | 37 轮，包含多次 10 帧短测和 300 秒连续采集 |
| `long` | 不适用 | 连续 300 秒 | 连续 300 秒对应的帧数 |

每轮都会重新打开并关闭设备。要检查反复开流的问题，选择 `standard`。只检查长时间连续传输，选择 `long`。

- `--wait 15` 最多等待枚举 15 秒，默认立即检查。`probe` 和 `test` 都支持这个选项。
- `--route direct` 要求设备直接挂在根集线器，`--route hub` 要求中间经过集线器。默认两者都可以。以 `probe` 显示的连接路径为准。
- `--image` 可传入本工程生成的 BIN 路径。程序核对旁边的清单，把目标名、控制器和摘要写入报告。板上版本仍以烧录回读记录为准。

## 查看结果

每次 `test` 打印本次报告目录和最终的 `PASS` 或 `FAIL`。省略 `--out` 时结果写入 `build/board/usbx/`。打开目录里的 `report.md` 查看各轮目标、实收和耗时。失败时先看最后一轮的 `run-*.log` 和可能生成的 `.err`。程序保留统计和 USB 配置描述符，不保存录音或视频文件。

```powershell
python $iso matrix --out $out
$record = Read-Host "粘贴一次通过的测试目录路径"
python $iso audit $record
```

`matrix` 在 `$out` 中生成 `matrix.md`，按示例和实际速率列出最近一次结果。指定过 `--image` 的记录按候选固件的目标名分表显示。测试同一目标的两个同速控制器时，分别指定 `--out` 以便对照。`NOT_RUN` 表示没有对应记录。

`audit` 用 `config.bin`、每轮原始统计和 `summary.json` 重新核对一份通过记录。缺轮、超时、数据比对失败都会阻止通过。

### 怎样看周期和速率

报告里的每轮耗时包含上位机启动、开流和关闭设备。要看稳定传输时的周期和速率，可对照 [USBX 示例的带宽计算](../../examples/USBX/README.md#等时传输的周期和带宽)和每轮 JSON 中的 `stats` 字段。

- **音频**用 `buffer_samples` 除以 16,000 得到每块 PCM 的时长（秒）。当前上位机固定采集 640 点，即 40 ms。若要了解更短的缓冲周期和交付抖动，见[音频交付间隔实测](../../examples/USBX/Device/Audio/README.md#音频交付间隔实测)。
- **视频**用 `(frames - 1) × 10,000,000 / span_100ns` 计算平均帧率，再按[每帧字节数](../../examples/USBX/Device/Video/README.md#图像数据率)换算图像数据率。
- **回显**用 `received` 核对有效包数，另查缺包、重复和乱序。当前测试不输出[逐包往返时间](../../examples/USBX/Device/IsoLoopback/README.md#回显速率和往返时间)。

音视频程序见 [examples/USBX/host](../../examples/USBX/host/README.md)，WinUSB 回显程序见 [echo.py](../../examples/USBX/Device/IsoLoopback/echo.py)。构建和运行脚本见 [suite](suite/README.md)，离线用例见 [checks](checks/README.md)。
