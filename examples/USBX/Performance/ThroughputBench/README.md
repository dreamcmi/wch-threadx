<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX 吞吐测试的固件构建、Windows 上位机用法和缓冲区配置。 -->

# USBX 吞吐测试

`ThroughputBench` 用同一套数据和计时方法测 CDC ACM 虚拟串口和 WinUSB。两种接口各有一份固件，共用一个 Windows 上位机。切换接口需要重新烧录。

第一次使用，从[构建和烧录](#构建和烧录)开始。板上已有固件，可以直接[跑一次读取](#先跑一次)。板端参数集中在 [bench_config.h](bench_config.h)，各项用法见[设备端配置](#设备端配置)。

读写方向以电脑为准。

| 想测什么 | 参数 | 数据流向 |
| --- | --- | --- |
| 电脑写入速度 | `--direction out` | 电脑发送，设备逐字校验 |
| 电脑读取速度 | `--direction in` | 设备生成数据，电脑接收并逐字节比对 |
| 连续回显速度 | `--direction echo` | 电脑发送，设备校验后原样发回，电脑再比对 |

## 先跑一次

上位机需要 Windows 10/11 和 Python 3.10 或更高版本，无需安装第三方 Python 包。关闭串口助手，在仓库根目录打开 PowerShell。下文的 `$tool` 都指向同一个脚本。

```powershell
$tool = "examples/USBX/Performance/ThroughputBench/speed.py"
python $tool --direction in --mib 4 --warmup 0 --rounds 1
```

这条命令读回 4 MiB。程序会自动查找测速设备，无需指定 COM 号。首行应显示 `cdc` 或 `winusb` 以及 `USB High Speed`。每轮的“校验通过”表示数据正确。末行的“未达标”表示读取中位数低于默认的 360 Mbps。

直接运行 `python $tool` 会依次测写入、读取和回显。每项先预热 1 轮，再测 8 轮，每轮 16 MiB。

## 构建和烧录

先在 [USBX 适配表](../../../../docs/usbx.md#适配情况) 中核对开发板和高速设备口，选用表中列出测速预设的板型。构建环境见[工程入口](../../../../README.md#先跑起来)。

### 选择接口

首次构建先用下面的命令准备默认目标的 SDK、ThreadX 和 USBX。已有依赖时可跳过这一步。

```powershell
python tools/fetch.py --usbx
```

**CDC ACM 虚拟串口**

```powershell
cmake --preset dual-usbx-speed-cdc
cmake --build --preset dual-usbx-speed-cdc
```

**WinUSB 批量传输**

```powershell
cmake --preset dual-usbx-speed-winusb
cmake --build --preset dual-usbx-speed-winusb
```

两个[预设](../../../../CMakePresets.json)都使用 `WCH_EXAMPLE=USBX/Performance/ThroughputBench` 和 `WCH_USBX_PORT=HS`，运行在单核纯 M 态。手动配置工程时，用 `WCH_USBX_WINUSB` 选择设备类，给两种配置分别指定构建目录。

| 接口 | `WCH_USBX_WINUSB` | 带引导的组合镜像 |
| --- | --- | --- |
| CDC ACM | `OFF` | `build/examples/dual-usbx-speed-cdc/v5f_pair.bin` |
| WinUSB | `ON` | `build/examples/dual-usbx-speed-winusb/v5f_pair.bin` |

### 接线顺序

预设对应的开发板上，P2 高速口和 P3 调试口共用引脚。**烧录时拔掉 P2，测速时断开 P3。**

1. 拔掉 P2，P1 留空。接好 P3 和 LinkE。若旧固件已启用 USB，按一下 RESET，在启动后的 5 秒内连接调试器。
2. 按[烧录说明](../../../../tools/README.md#用原厂工具烧录)核对目标和写入范围，备份原固件和[片内存储分区](../../../../boards/dual/README.md#片内-flash-存储分区)。从程序区偏移 0 写入表中的 `v5f_pair.bin`，完成后回读校验。单独的 `v5f.bin` 不含引导程序。
3. 停止调试，断开板端 P3，用 USB 数据线将 P2 接到电脑。按一下 RESET，等至少 5 秒。CDC 版在设备管理器的“端口”下显示一个 COM 口。WinUSB 版没有 COM 口，直接运行上位机即可。
4. 运行[首次读取命令](#先跑一次)。换固件前先退出上位机，拔掉 P2，再接回 P3。

## 比较两种接口

保持同一块板、运行核、USB 线和电脑端口。烧好一份固件后只运行对应的命令。两条命令都先测写入再测读取，每个方向正式测 32 轮，每轮 16 MiB，单向合计 512 MiB。

```powershell
$tool = "examples/USBX/Performance/ThroughputBench/speed.py"
$log = "build/examples/usb-speed"
New-Item -ItemType Directory -Force -Path $log | Out-Null

# 板上运行 CDC 固件时
python $tool --device cdc --direction both --rounds 32 --json "$log/cdc.json"

# 换成 WinUSB 固件后
python $tool --device winusb --direction both --rounds 32 --json "$log/winusb.json"
```

比较两个文件中相同方向的 `summary.out.median_mbps` 或 `summary.in.median_mbps`。每轮的 `bytes`、`elapsed_ns`、`verified` 和 `warmup` 在 `rounds` 数组中。重复运行会覆盖同名文件，保留多组数据时请换文件名。

## 调整传输大小和缓冲区

| 想改什么 | 在哪里改 | 何时生效 |
| --- | --- | --- |
| 设备端数据块、USBX 内存池、单轮上限、超时和线程 | [bench_config.h](bench_config.h) | 重新构建并烧录对应固件 |
| 电脑每轮传多少、每笔多大、同时排几笔 | [命令行参数](#上位机参数) | 下次运行上位机 |
| Windows 建议的串口收发队列容量 | [windows_usb.py](windows_usb.py) 的 `setup_cdc()` | 重新运行脚本，使用 EXE 时重新打包 |

### 设备端配置

CDC 和 WinUSB 共用 [bench_config.h](bench_config.h)。修改文件开头对应的 `#define`，保留后面的编译期检查。下表各行的改法可以单独使用。涉及内存分配时，还需要核对总占用。

| 宏 | 默认值 | 作用和改法 |
| --- | --- | --- |
| `BENCH_BLOCK_BYTES` | `(180u * 1024u)` | 每块数据缓冲的字节数。程序固定分配两块。改成 `(120u * 1024u)` 可节省 120 KiB。块长必须大于 0，且是高速批量端点包长 512 B 的整数倍 |
| `BENCH_USBX_POOL_BYTES` | `(12u * 1024u)` | USBX 初始化和设备类注册使用的内存池，单位为字节。若初始化提示内存不足，可先减小数据块，再把池调到 `(16u * 1024u)`。池大小必须大于 0，实际够不够用要检查设备能否正常初始化和枚举 |
| `BENCH_MAX_MIB` | `64u` | 设备接受的单轮数据量上限，范围为 1～64 MiB。改成 `32u` 后，运行上位机时使用 `--mib 32` 或更小的值。超过上限的命令不会收到 `RDY1` |
| `BENCH_IO_TIMEOUT_TICKS` | `(3u * TX_TIMER_TICKS_PER_SECOND)` | 单次 USBX 收发最多等 3 秒。改成 `(2u * TX_TIMER_TICKS_PER_SECOND)` 即为 2 秒。必须大于 0 且小于 `UX_WAIT_FOREVER`。等待下一轮首条命令时可以一直阻塞 |
| `BENCH_RX_GAP_US` | `0u` | OUT 收到整包后，是否用空闲间隔结束本次接收。定长测速保留 `0u`。排查变长接收时可设为 `40u`，单位为微秒，允许 2～65536。间隔过短可能导致一块数据还没收齐就返回，当前轮次随即终止 |
| `BENCH_PRODUCER_STACK_BYTES` | `3072u` | 生产线程 `speed_rx` 的栈，负责启动 USBX、接收命令、接收或生成数据。增加初始化代码或局部变量后，可单独改为 `4096u` |
| `BENCH_CONSUMER_STACK_BYTES` | `3072u` | 消费线程 `speed_tx` 的栈，负责校验和发送。增加校验逻辑后，可单独改为 `4096u` |
| `BENCH_THREAD_PRIORITY` | `5u` | 两个线程共用的 ThreadX 优先级，数值越小优先级越高。当前预设可选 4～31。改成 `6u` 会同时降低两个线程的优先级 |

#### 调整设备端内存

[example.c](example.c) 交替使用两块数据缓冲。生产线程填充或接收一块时，消费线程可以校验或发送另一块。最后一块只传剩余字节。调整 `BENCH_MAX_MIB` 不改变这两块缓冲的大小。

使用表中的组合镜像时，两块数据缓冲、USBX 内存池、命令帧和驱动的控制端点缓冲共用 `.usb_dma` 段。当前[链接脚本配置](../../../../cmake/dual/usbx.cmake)给这个段预留了 376 KiB。默认两块数据占 360 KiB，内存池占 12 KiB，另外两个缓冲共占 576 B，剩余 3520 B。只把内存池从 12 KiB 增至 16 KiB 会超出容量。

例如要给 USBX 留出 16 KiB，同时减少 DMA 内存占用，在 `bench_config.h` 中替换这两行。

```c
#define BENCH_BLOCK_BYTES (120u * 1024u)
#define BENCH_USBX_POOL_BYTES (16u * 1024u)
```

两块数据加内存池共用 256 KiB。重新构建后，查看链接输出中的 `USB_DMA` 一行，或在构建目录的 `v5f.map` 中查找 `.usb_dma`。实际占用还包括控制缓冲和对齐填充。

[USBHS 驱动](../../../../ports/usbx/usbhs/usbhs_burst_dma.c)每段 DMA 最多传 60 KiB。180 KiB 的数据块分三段，120 KiB 分两段，由完成中断接续。改块长时只改 `BENCH_BLOCK_BYTES`，驱动中的 `BURST_SIZE` 保持原值。

#### 调整超时和线程

- 设备端超时按 ThreadX 节拍计数。当前每秒 1000 个节拍，`500u` 表示 500 毫秒。上位机在 [windows_usb.py](windows_usb.py) 中单独设置 `TIMEOUT`，默认 5000 毫秒。若只延长设备端超时，电脑仍可能先结束等待。
- 两个线程栈都以字节为单位，分别分配在普通 RAM 中。每个栈至少为 `TX_MINIMUM_STACK`，当前是 1024 B，大小须为 16 B 的整数倍。这个下限只保证满足创建线程的要求。缩小线程栈后要检查运行时的栈余量。
- 生产线程生成一块数据后调用 `tx_thread_relinquish()`，让同优先级的消费线程开始发送。两个线程的优先级数值都必须大于 `UX_EX_CTRL_PRIORITY` 且小于 `TX_MAX_PRIORITIES`。抢占阈值固定为 `UX_EX_CTRL_PRIORITY`，避免提交传输时接口被控制线程撤销。

#### 让配置生效

保存头文件后，构建要测试的固件。已有构建目录时，直接运行对应的构建命令即可。

```powershell
# CDC
cmake --build --preset dual-usbx-speed-cdc

# WinUSB
cmake --build --preset dual-usbx-speed-winusb
```

按[接线顺序](#接线顺序)烧录刚生成的组合镜像，再运行[首次读取命令](#先跑一次)。如果把单轮上限设成了 1～3 MiB，记得同步调小首次读取命令中的 `--mib 4`。比较两种接口时，使用同一份配置分别构建两份镜像。

### 电脑每次读多少，排几笔

`--mib` 设置一轮的总量。`--chunk-kib` 设置上位机每次发起的请求大小。`--depth` 设置每个方向最多同时排队的请求数。

例如每轮读 16 MiB，每笔 256 KiB，一轮共 64 笔。队列深度为 4 时，先提交 4 笔，共 1 MiB。每完成一笔就补一笔，直到全部提交，再等最后几笔读完。

```powershell
python $tool --device cdc --direction in --mib 16 --chunk-kib 256 --depth 4
```

若一轮只有 4 MiB，每笔 1 MiB，即使设置 `--depth 8`，也只会提交 4 笔。实际使用的每笔字节数和队列深度见 JSON 每轮的 `chunk_bytes` 和 `depth`。

### Windows 串口缓冲区在哪里改

[windows_usb.py](windows_usb.py) 的 `setup_cdc()` 调用 [SetupComm](https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-setupcomm)。最后两个参数分别是建议的接收和发送队列容量，单位为字节，默认各 512 KiB。

```python
check(bind(kernel, "SetupComm", B, P, D, D)(handle, 524288, 524288))
```

只想试 1 MiB 的接收队列时，把第一个 `524288` 改成 `1048576`，保留第二个值。保存后重新运行脚本即可。使用打包程序时需要重新打包。两种情况都不用重烧设备。

驱动可以自行分段。即使上位机一次读取 1 MiB，底层 USB 请求仍可能只有 4 KiB。要核对实际大小和同时在途的请求数，可用 [Windows USB 事件跟踪](https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/how-to-capture-a-usb-event-trace) 查看同一 IN 管道的提交和完成事件。正式测速前关闭跟踪。

## 上位机参数

运行 `python $tool --help` 可查看当前版本的选项。

| 选项 | 默认值 | 取值和用途 |
| --- | --- | --- |
| `--device` | `auto` | `auto` 自动识别，`cdc` 或 `winusb` 只打开指定类型的测速设备 |
| `--direction` | `all` | `out` 写，`in` 读，`echo` 回显，`both` 先写后读，`all` 依次测三项 |
| `--mib` | `16` | 每轮 1～64 MiB |
| `--chunk-kib` | `1024` | 每笔 4～4096 KiB，取 4 的整数倍 |
| `--depth` | `8` | 每方向同时排队 1～32 笔 |
| `--warmup` | `1` | 每方向预热 0～100 轮，校验数据，不计入汇总 |
| `--rounds` | `8` | 每方向正式测 1～1000 轮 |
| `--target-mbps` | `360` | 分别检查读、写中位数。设为 0 时只检查数据完整性 |
| `--json` | 不保存 | 写入指定文件，所在目录须已存在 |
| `--cdc-poll-cpu N` | 关闭 | 仅用于 `--device cdc --direction in`，把测速线程固定到逻辑处理器 N 并轮询 |
| `--no-raw` | 关闭 | 关闭 WinUSB 数据读取的 `RAW_IO` 策略，使用普通读请求 |

**比较 CDC 等待方式。** 第一条等待完成事件，第二条在逻辑处理器 0 上轮询。编号从 0 开始，须选当前进程可用的处理器。轮询期间会占用一个逻辑处理器，退出时恢复原来的线程亲和性。

```powershell
python $tool --device cdc --direction in --rounds 32
python $tool --device cdc --direction in --rounds 32 --cdc-poll-cpu 0
```

**比较 WinUSB 读取方式。** 默认只对数据读启用 `RAW_IO`，握手帧和完成帧走普通读。若提示每笔请求超过驱动上限，按提示调小 `--chunk-kib`，两次测试使用同一大小。

```powershell
python $tool --device winusb --direction in --rounds 32
python $tool --device winusb --direction in --rounds 32 --no-raw
```

## 结果怎么看

每个方向单独统计正式轮次的中位数、最小值和最大值。读写分别按中位数判定，`at_target` 记录达到目标的轮数。回显只判定完整性。回显 16 MiB 需要先写 16 MiB 再读回 16 MiB，计算速率时只计 16 MiB。

`Mbps = 有效字节数 × 8 ÷ 耗时秒数 ÷ 1,000,000`，`MB/s = Mbps ÷ 8`。例如 360 Mbps 等于 45 MB/s。

| 退出码 | 含义 | 检查方法 |
| --- | --- | --- |
| `0` | 所选项目通过 | 查看各方向的汇总 |
| `1` | 设备打开、传输或校验失败 | 查看终端错误和 JSON 的 `error`，已完成的轮次保留在 `rounds` 中 |
| `2` | 参数有误，或单向速率未达标 | 参数错误会打印用法。测速完成但未达标时，JSON 的 `status` 为 `below_target` |

找不到设备时，先确认烧的是测速固件，再检查数据线、USB 口和其他占用串口的程序。上位机按专用序列号识别设备，普通回显固件和全速连接无法参加测试。遇到短传输、超时或数据不符，退出上位机，复位开发板，等高速设备重新枚举后再测。

## 计时和帧格式

[speed.py](speed.py) 负责发命令、排队和统计。[transport.h](transport.h) 定义设备描述符和收发接口。两种固件均使用 EP1 OUT 和 EP2 IN。WinUSB 使用[公共 Microsoft OS 描述符](../../common/ux_winusb_ms.h)，CDC 按约定长度连续传输，块间不补零长度包。

每个字段都是小端 32 位整数，首字段为四个 ASCII 字节。方向值 1、2、3 分别表示写、读、回显。协议接受 4 KiB 的正整数倍，最大 64 MiB。有效数据从种子开始，每个 32 位字加 1。

| 帧 | 发送方 | 字段 |
| --- | --- | --- |
| `USB1` | 电脑 | 标记、方向、字节数、种子 |
| `RDY1` | 设备 | 标记、方向、字节数、种子 |
| `GO!1` | 电脑，仅读取时发送 | 标记、方向、字节数、种子 |
| `END1` | 设备 | 标记、方向、字节数、种子、错误字数 |

电脑收到 `RDY1` 后，读取和回显都会预先提交读请求。读取从发出 `GO!1` 前开始计时，写入和回显从提交有效数据前开始计时，三项都在收齐 `END1` 时停表。设备生成和校验数据的时间计入结果，电脑准备数据、逐字节比对和打印结果的时间不计入。

## 打包成 Windows 可执行文件

在已安装 PyInstaller 的 Python 环境中，从仓库根目录运行以下命令。生成的 `USB-Speed.exe` 接受与脚本相同的参数，拷到其他 Windows 电脑后可直接运行。

```powershell
python -m PyInstaller --onefile --console --noupx --name USB-Speed --distpath build/examples/host --workpath build/examples/host/work --specpath build/examples/host examples/USBX/Performance/ThroughputBench/speed.py
.\build\examples\host\USB-Speed.exe --help
```
