<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX CDC ACM 虚拟串口回显示例说明。 -->

# USBX CDC ACM 虚拟串口回显（`USBX/Device/CdcAcmEcho`）

## 示例功能

使用 Eclipse ThreadX USBX 官方 CDC ACM 设备类枚举为标准虚拟串口（COM / `/dev/ttyACM*`），通过接收/发送双线程与 DMA 缓冲环并行回显主机发送的全部字节，并响应波特率、数据位、DTR/RTS 控制线变更回调。

## 主要 API

- `ux_system_initialize()` / `ux_device_stack_initialize()`（经 `ux_example_stack_start()` 封装）
- `ux_device_stack_class_register()`（注册 `ux_device_class_cdc_acm_entry`）
- `ux_device_class_cdc_acm_ioctl()`（设置读超时、查询线路参数与 DTR/RTS）
- `ux_device_class_cdc_acm_read()` / `ux_device_class_cdc_acm_write()`
- `ux_example_dcd_start()`（底层 WCH USBHS/USBFS 启动）

## 依赖组件

- ThreadX
- USBX（Device Core + CDC ACM 类）

## 必要配置宏

- `UX_DEVICE_SIDE_ONLY`
- `UX_DEVICE_ENDPOINT_BUFFER_OWNER=1`、`UX_DEVICE_CLASS_CDC_ACM_ZERO_COPY`、`UX_DEVICE_CLASS_CDC_ACM_TRANSMISSION_DISABLE`。普通回显还启用 `UX_DEVICE_CLASS_CDC_ACM_WRITE_AUTO_ZLP`。CH585M、X315 和 H417 的[连续回显](#连续回显)由发送线程决定何时补零长度包（ZLP）。
- `WCH_USBX_FS`（选择全速口时由 CMake 定义）
- `WCH_USBHS_DMA`（CH32H417 V5F 高速构建自动将缓冲放置于 `.usb_dma` 共享 SRAM）

## 硬件要求

- **CH592F** 使用 [PB10、PB11 全速口](#ch592f)。
- **CH585M** 使用 [P1 全速口或 P4 高速口](#ch585m)。
- **CH32X315MCU6** 使用 [P1 高速 USBHS 口](#ch32x315mcu6)（`single-usbx-x315`）。
- **CH32V317WCU6**：P4 高速 USBHS 口（`-DWCH_USBX_PORT=HS`）或 P6 全速 USBFS 口（`-DWCH_USBX_PORT=FS`）
- **CH32H417QEU6**：P2 高速 USBHS 口（`-DWCH_USBX_PORT=HS`，与 PB8/PB9 调试口复用，上电预留 5 秒调试窗口）或 P1 全速 USBFS 口（`-DWCH_USBX_PORT=FS`）

## 初始化及运行方法

### CH592F

用数据线把 [CH592F 的 USBFS 设备口](../../../../boards/single/ch592/README.md)接到电脑。PB10 接 D−，PB11 接 D+，两端共地。用 WCH-LinkE 供电时，避免把 USB 的 VBUS 与调试器供电直接并联。

在仓库根目录构建。需要导出 MRS3 工程时再执行最后一条命令。

```powershell
python tools/fetch.py --target ch592f --usbx
$preset = "single-usbx-ch592f-fs"
cmake --preset $preset
cmake --build --preset $preset
python tools/mrs.py "build/examples/$preset"
```

核对[型号和写入范围](../../../../tools/README.md#用原厂工具烧录)，将 `build/examples/single-usbx-ch592f-fs/single.bin` 写入应用 Flash，起始地址为 `0x00000000`。回读校验后复位，按 VID/PID `1A86:FE0C` 和序列号 `WCH592FS01` 找到虚拟串口。WCH-LinkE 的调试串口不参与回显。

收发线程共用 3 个 1 KiB 缓冲块。先发 64 B，确认收到相同的 64 B，再按[预期运行结果](#预期运行结果)检查连续回显。USBFS 独占 TMR2 检测整包后的空闲间隔。

### CH585M

CH585M-R1 的 P1 全速口和 P4 高速口共用一条 5 V 电源线。**用 LinkE 供电时，先隔离 P1 和 P4 的 VBUS，保留 D−、D+ 和 GND，避免电源并联。**引脚和时钟见[板级说明](../../../../boards/single/ch585/README.md)。

按下表选择 `$preset`，在仓库根目录运行以下命令。需要导出 MRS3 工程时再执行最后一条。

```powershell
python tools/fetch.py --target ch585m --usbx
$preset = "single-usbx-ch585m"
cmake --preset $preset
cmake --build --preset $preset
python tools/mrs.py "build/examples/$preset"
```

| `$preset` | 设备口 | 回显缓冲 | USB 序列号 |
| --- | --- | --- | --- |
| `single-usbx-ch585m` | P4 高速 | 2 × 8 KiB | `WCH585HS01` |
| `single-usbx-ch585m-stream` | P4 高速，[连续回显](#连续回显) | 2 × 24 KiB | `WCH585HS01` |
| `single-usbx-ch585m-fs` | P1 全速 | 3 × 1 KiB | `WCH585FS01` |

每个镜像只启用一个端口，换口时需重新加载对应的固件。实板验证用的是重定位到 SRAM 的镜像，复位或断电后要重新加载。若要把构建目录下的 `single.bin` 写入 Flash，先核对[芯片型号和写入范围](../../../../tools/README.md#用原厂工具烧录)。

在电脑上用 VID/PID `1A86:FE0C` 和表中序列号找到对应的虚拟串口，按[预期运行结果](#预期运行结果)核对回显。虚拟串口只回传收到的数据。要看板端日志，用调试器查看 `example_log_ring` 和 `example_log_head`。

### CH32X315MCU6

在原厂 CH32X315MCU-R0-1V0 上，用配套数据线把 P1 接到电脑。P1 的 D− 接 PD6，D+ 接 PD7。P2 的 Type-C 没有接 USB 数据线。由 P1 单独供电，打开 S1。要同时使用 LinkE 调试，先断开 LinkE 的供电线，P7 只接 GND、SWDIO 和 SWCLK。

在仓库根目录运行以下命令。需要导出 MRS3 工程时再执行最后一条。

```powershell
python tools/fetch.py --target ch32x315mcu6 --usbx
cmake --preset single-usbx-x315
cmake --build --preset single-usbx-x315
python tools/mrs.py build/examples/single-usbx-x315
```

主机能持续读写时，可把上面三条构建和导出命令中的 `single-usbx-x315` 换成 `single-usbx-x315-stream`。这个预设使用两块 10.5 KiB 缓冲，控制线程栈为 2 KiB。

实板验证时用 `-Os` 和链接时优化（LTO）让连续回显程序和缓冲都能放进 SRAM。用这种方式运行，复位或断电后需重新加载。要从 Flash 启动，可用[原厂工具](../../../../tools/README.md#用原厂工具烧录)写入对应预设目录下的 `single.bin`。**写入会覆盖原固件。** 先核对芯片 ID 和写入范围，从程序区偏移 0 开始按文件长度写入，回读比对后再复位。

在电脑上选择 VID/PID 为 `1A86:FE0C` 的虚拟串口，注意与 LinkE 调试串口区分。按[预期运行结果](#预期运行结果)核对回显。

X315 在 P1 使用[突发 DMA](../../../../ports/usbx/usbhs/README.md#x315-p1-突发传输)，用 TIM2 检测整包后的空闲间隔。[连续回显](#连续回显)实测时，主机同时挂起 4 笔读和 4 笔写，每次读 256 KiB、写 1 MiB，收齐后逐字节比对。Windows 上先写 64 KiB 再延迟读取，接收队列满时可能超时或丢字节。

**用 LinkE 调试时，尽量在同一次 OpenOCD 连接中启动程序、收发数据和查看计数。** 在这块板上用 WCH-LinkE 2.23 重新连接运行中的程序后，`RCC->CFGR0` 从 `0x0082000A` 变为 `0x0086000A`，内核和 HCLK 从 240 MHz 降到 120 MHz。此时电脑仍能看到串口，写入 511 B 却会超时。遇到这种情况，重新启动固件，让 `SystemInit()` 恢复时钟。SRAM 调试时需重新加载镜像。

### CH32V317WCU6 和 CH32H417QEU6

```powershell
# CH32V317 高速 USBHS（P4）
cmake --preset single-usbx-v317
cmake --build --preset single-usbx-v317

# CH32H417 全速 USBFS（P1）
cmake --preset dual-usbx-fs -DWCH_EXAMPLE=USBX/Device/CdcAcmEcho
cmake --build --preset dual-usbx-fs

# CH32H417 高速 USBHS（P2）
cmake --preset dual-usbx-hs -DWCH_EXAMPLE=USBX/Device/CdcAcmEcho
cmake --build --preset dual-usbx-hs

# CH32H417 高速 USBHS（P2），主机持续读写
cmake --preset dual-usbx-hs-stream
cmake --build --preset dual-usbx-hs-stream
```

V317 P4 默认用 [TIM2 检测整包后的空闲间隔](../../../../ports/usbx/usbhs/README.md#整包空闲检测)。只发 512 B 时，设备收到整包后启动 40 µs 单次计时。到期时若没有后续数据，就把这 512 B 交给回显线程。若 ThreadX 要用 TIM2，配置时加 `-DWCH_USBX_V317_GAP=OFF`，恢复 2 个节拍的读超时。P6 不占用 TIM2。

H417 P2 两个预设都用两块 8 KiB 缓冲、4 KiB 控制线程栈和 TIM6，空闲检查间隔为 40 µs。V3F 运行时写入 `v3f.bin`，V5F 运行时写入带引导程序的 `v5f_pair.bin`。接线要求见[注意事项](#注意事项)。

### 连续回显

主机持续提交异步读写时，CH585M P4 可选 `single-usbx-ch585m-stream`，X315 P1 可选 `single-usbx-x315-stream`，H417 P2 可选 `dual-usbx-hs-stream`。这三个预设都启用 `WCH_USBX_CDC_STREAM`。主机先提交读请求再写入，读完一笔就补一笔。若主机每写一块就停下来等回显，建议用普通预设。

发送线程写完整块后先归还缓冲，最多等 1 个节拍。下一块就绪就直接续发，超时才补 ZLP。写完未满的块时不再等待，最后一包为整包就补 ZLP，短包结尾无需补包。连接已断开或会话已切换时，旧会话不再补包。

## 预期运行结果

1. 启动日志 `USBX CDC ACM Echo ready` 表示控制器已就绪。未接主机时接收线程阻塞等待，稍后接入也能枚举。H417 P2 需先断开板端 LinkE 接线，接入 USB 数据线后等待 5 秒调试窗口结束。
2. 主机配置完成后，板端日志出现 `CDC ACM activated`。打开设备的虚拟串口（产品字符串 `WCH USBX CDC Echo`），可在板端观察主机设置的波特率和 DTR/RTS 变化。
3. 分别发送 63、64、65 B（全速）或 511、512、513 B（高速），逐次按发送长度收齐并比较回显。整包和短包均应逐字节一致，`example_count` 按成功写回的字节数累计。重新枚举后需重新打开串口，旧会话的排队数据会丢弃。

## 注意事项

- H417 P1 已验证先启动再接入主机，以及复位后重新枚举和回显。P2 与 P3 共用 PB8/PB9，烧录前断开 P2，回读后断开 P3 再接 P2 并复位。

- 示例使用演示 VID/PID（`0x1A86` / `0xFE0C`），量产产品须替换为合法申请的 VID/PID。
- CDC 按字节流回显。短包和满块立即交付。空闲检查间隔不能用来划分消息。ZLP 不计入回显字节数。
- 接收/发送线程将抢占阈值设为 3（与 WCH DCD 控制线程优先级相同），修改优先级时须同步核对阈值。
