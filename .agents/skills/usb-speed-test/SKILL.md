---
name: usb-speed-test
description: 在 wch-threadx 工程中实测、复测或排查 USBX CDC ACM 单串口和 WinUSB 的读写吞吐、连续回显及 360 Mbps 目标，或复核 ThroughputBench 测速 JSON。用于“测 USB 速度”“CDC 读取慢”“对比 WinUSB”等请求。普通枚举测试、U 盘拷贝和网络测速不适用。
---

# USBX 速度测试

从仓库根目录工作。先读项目约定和 `examples/USBX/Performance/ThroughputBench/README.md`，核对 `bench_config.h`、`speed.py --help` 和 `docs/usbx.md` 的适配表。遵循用户指定的接口、方向、时限和负载。若只要求审核数据、说明配置或撰写文档，直接处理对应资料，不操作硬件。

## 选对设备和固件

- 优先测当前接入的测速设备。只测 CDC 时用一个原生 COM 口，保持串口驱动不变。未经要求不合并多个串口、不切换到 WinUSB。两种接口对照需要分别烧录，两次尽量用同一块板、核、工具链、线缆、主机口和电源状态。
- 核对实际板型、设备序列号、协商速度、驱动及 USB 连接路径。使用示例上位机的设备检查，不能仅凭 COM 号、VID/PID 或接口标称速率认定设备。普通回显固件不支持测速协议。遇到多个候选设备、板型不符、端口占用或无法确认写入范围时先排除歧义。
- 需要验证新代码时先记录 Git 提交和工作区差异，再构建相应预设。已烧入且能确认版本一致时可直接复测。镜像来源不明时标注“当前板载版本未核实”，不要将结果归给最新源码。板端调参优先改 `bench_config.h`，单纯测速保留 Port 层、驱动、系统设置及固件源码不变。
- CDC 使用 `dual-usbx-speed-cdc`，WinUSB 使用 `dual-usbx-speed-winusb`。在仓库根目录运行 `cmake --preset 预设名` 和 `cmake --build --preset 预设名`。目标不在适配表中时说明限制，不套用其他目标的烧录方式。

## 只有需要烧录时才换线

按用户已有授权和板级说明操作。未获覆盖固件的授权时，先完成可做的检查，再说明会覆盖的内容。当前预设对应的 P2 与 P3 共用引脚，以下步骤仅适用于这块板。

1. 关闭测速工具及调试会话。需要用户接线时，一次只通知当前步骤，等用户确认并检查设备状态。拔掉 P2，保持 P1 空着，接 P3 和 LinkE。旧测速固件复位后约 5 秒启用 P2，先准备好连接工具，再通知用户按一次 RESET。
2. 用原厂工具核对芯片 ID 和存储布局，备份原固件及存储区。使用带引导的 `build/examples/预设名/v5f_pair.bin` 时从程序区偏移 0 写入，禁止把独立的 `v5f.bin` 当组合镜像写入。不要整片擦除。记录镜像 SHA-256，烧录后独立回读并确认存储区未变。
3. 写入或读回出现异常时保留日志，先查连接并做只读复核。不要自动反复擦写，未通过校验不切到测速。调试停止后，再通知用户断开板端 P3、接 P2 到电脑并复位。等待至少 5 秒，核对高速枚举。只跑同一固件时无需反复插拔。

## 正式测试

默认使用以下条件。用户指定其他负载时按要求执行，记录差异并与标准结果分列。不要为达到目标改轮数、降低门槛或剔除慢样本。

| 项目 | 约定 |
| --- | --- |
| 方向 | 电脑视角。写入为 OUT，读取为 IN。未指定时测 `all`，只测读写用 `both`，单项用 `in`、`out` 或 `echo` |
| 每个方向 | 预热 1 轮，正式 32 轮，每轮 16 MiB，正式有效载荷 512 MiB |
| 上位机 | 每笔 1024 KiB，每方向队列深度 8。CDC 默认事件等待，WinUSB 数据读开 RAW_IO。关闭分析跟踪 |
| 判定 | OUT 和 IN 分别比较未取整的中位数与 360 Mbps。回显只判完整性，吞吐只算一份有效数据 |

下例测单口 CDC。按任务调整前两个变量。结果放仓库外，目录按项目已有归档规则选择，每次使用新文件。先保存测速退出码，再做复核。

```powershell
$device = "cdc"
$direction = "all"
$tool = "examples/USBX/Performance/ThroughputBench/speed.py"
$archive = Join-Path (Split-Path -Parent $PWD.Path) "usb-speed-results"
New-Item -ItemType Directory -Force -Path $archive | Out-Null
$result = Join-Path $archive "$device-$direction-$(Get-Date -Format yyyyMMdd-HHmmss-fff).json"
python $tool --device $device --direction $direction --warmup 1 --rounds 32 --mib 16 --chunk-kib 1024 --depth 8 --target-mbps 360 --json $result
$testExit = $LASTEXITCODE
```

- 测速退出码 0 表示所选项通过。1 表示枚举、传输或校验失败。2 既可能是参数错误，也可能是测速完整但低于目标，结合本次生成的 JSON 和终端输出判断。断线、短传输、超时、错误字或顺序错误时保留原始记录，停止本轮，排查后用新文件重测。没有本次数据就写明未测。
- 沿用 USB1 协议。读从提交 GO 前开始计时，写和回显从提交数据前开始，收到匹配的 END1 后停表。设备校验收到的每个字，电脑逐字节比对读取和回显数据。预热也要校验，但不计入统计。每轮 `Mbps = bytes × 8000 / elapsed_ns`，`MB/s = Mbps / 8`。禁止相加读写速度或把回显速度翻倍。
- 在仓库根目录运行随工程提供的 [scripts/check_result.py](scripts/check_result.py) 独立复算。脚本只读取文件，不能确认实际接线或固件身份。

```powershell
$check = ".agents/skills/usb-speed-test/scripts/check_result.py"
if (Test-Path -LiteralPath $result) {
    python $check $result --device $device --direction $direction
    $auditExit = $LASTEXITCODE
}
```

复核退出码 0 表示所选标准项通过，1 表示记录无效或不完整，2 表示标准单向中位数未达标，3 表示参数或等待方式不同，按专项测试单列。回显单项通过不能推断单向达标。旧记录复核必须标注时间和来源。

## 排查与汇报

- 先复现默认结果，再一次只改一个因素，交替重复并保留全部样本。CDC 可对照请求大小、深度或 `--cdc-poll-cpu N`，注明轮询占用。WinUSB 可单测 `--no-raw`。核对板端块长、USBX 内存池和 DMA 容量，保持两端的协议长度和超时匹配。
- 区分应用请求、串口队列、驱动实际 USB 请求、端点包长和 DMA 段长。若需 Windows 跟踪，只采短时 USB 请求头，按同一管道配对并在结束时停掉自己开的跟踪会话。比较在途数和完成间隔，另跑关闭跟踪的正式组。若实测每次仅一笔 4096 B 在途，360 Mbps 要求平均间隔不超过 91.02 µs。这个条件不代表所有主机或芯片的上限。
- 先给结论，再按接口和方向列出正式轮数、校验情况、中位数、最小值、最大值、达标轮数及目标。附原始文件位置、固件身份、板型与主机条件、实际参数、异常和未验证项。关闭串口、调试和跟踪，说明板上保留的固件及接线。
