<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX Audio 1.0 音频流设备示例说明。 -->

# USBX Audio 1.0 音频设备（`USBX/Device/Audio`）

## 示例功能

[example.c](example.c) 用 USBX Audio 1.0 设备类模拟麦克风，输出 16 kHz、16 位、单声道 PCM。信号是固件生成的 1 kHz 正弦波，不需要外接麦克风。主声道可静音，音量范围为 −16 至 0 dB，步长 1 dB，初始为 −2 dB。设备只声明 16 kHz 一档采样率。

接口 0 处理控制请求。接口 1 在 Alt 0 时不占用等时带宽。主机选择 Alt 1 后，工作线程预填 4 包，再启动 USBX 写线程。每次等时 IN 完成后，回调唤醒工作线程补一包。两种速率都使用 `0x81`，端点最大包长为 64 字节，每包实际发送 16 个采样点，共 32 字节。

| 实际总线速率 | 描述符 `bInterval` | 传输间隔 |
| --- | ---: | --- |
| 全速，包括 USBHS 降到全速时 | 1 | 1 帧，即 1 ms |
| 高速 | 4 | 8 个微帧，即 1 ms |

## 主要 API

- `ux_device_stack_class_register()`（注册 `ux_device_class_audio_entry`）
- `ux_device_class_audio10_control_process()`（UAC 1.0 静音/音量/采样率控制请求）
- `ux_device_class_audio_transmission_start()`
- `ux_device_class_audio_frame_write()` / `ux_device_class_audio_write_thread_entry`

## 依赖组件

- ThreadX
- USBX（Device Core + Audio 1.0 类）

## 必要配置宏

- `UX_DEVICE_SIDE_ONLY`
- `UX_DEVICE_ENDPOINT_BUFFER_OWNER=0`
- `UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH` 和 `UX_SLAVE_REQUEST_DATA_MAX_LENGTH` 分别限制控制和数据请求的缓冲大小，默认各 512 字节。单核目标的 SRAM 不超过 12 KiB 时改为各 256 字节，音频设备的 USBX 内存池为 3456 字节，实际音频包仍为 32 字节。
- `WCH_USBX_ISO`（选择 Audio 示例后由 [CMake](../../../../cmake/usbx.cmake) 开启）

`AUDIO_INTERVAL_FS` 和 `AUDIO_INTERVAL_HS` 决定服务周期。`AUDIO_FRAME_BYTES` 按采样率和服务周期计算，编译时检查两种速率的周期是否一致、正弦波表能否填满一包，以及包长能否放入端点缓冲。

## 硬件要求

按[等时传输的引脚与时钟表](../../../../ports/usbx/README.md#等时传输)选择设备口。完整型号支持的端口列在 [targets.json](../../../../manifests/targets.json) 的 `usbx_iso` 中。换开发板时按原理图核对 DM、DP 和晶振。

H417 评估板的 P2 和 P3 复用引脚，烧录时拔下 P2，校验后停止调试并断开 P3，再接 P2、复位，等待约 5 秒。V317 的 P4 与 P6 共用供电线，按[板级接线说明](../../../../boards/single/ch32v317/README.md#双口供电)使用其中一个口。

H417 P1 全速和 P2 高速均已通过反复开流和波形比对。P2 用 V5F 运行时，保留[示例公共层](../../common/ux_example_common.h)对线程栈和 DMA 缓冲的分开分配。实测范围见[实板记录](../../../../docs/usbx.md#实板记录)。

## 初始化及运行方法

在 Windows 上逐点核对波形或反复打开音频流，见 [USBX 等时测试工程](../../../../tests/usbx/README.md)。测试名为 `audio`。

在仓库根目录运行。第一组命令以 V317 评估板的 P4 高速口为例，P6 全速口将 `$port` 改为 `FS`。其他单核板替换 `$part` 和 `$port`，每个型号和端口使用独立构建目录。烧录 `$out/single.bin`。

```powershell
$part = "ch32v317wcu6"
$port = "HS"
$out = "build/examples/ux-audio-$part-$port"
python tools/fetch.py --target $part --usbx
cmake --preset single-release -B $out -DWCH_TARGET=$part -DWCH_USBX_PORT=$port -DWCH_EXAMPLE=USBX/Device/Audio
cmake --build $out
```

H417 评估板按设备口选择构建目录。P1 烧录 `ux-audio-h417/v3f.bin`，P2 烧录 `ux-audio-h417-hs/v5f_pair.bin`，后者包含 V3F 引导和 V5F 应用。

```powershell
python tools/fetch.py --target ch32h417qeu6 --usbx
cmake --preset dual-usbx-fs -B build/examples/ux-audio-h417 -DWCH_EXAMPLE=USBX/Device/Audio
cmake --build build/examples/ux-audio-h417 --target v3f

cmake --preset dual-usbx-hs -B build/examples/ux-audio-h417-hs -DWCH_EXAMPLE=USBX/Device/Audio
cmake --build build/examples/ux-audio-h417-hs
```

## 预期运行结果

1. 烧录所选镜像并连接对应设备口。板端输出 `USBX Audio 1.0 registered (16000 Hz mono PCM)`。
2. 在录音程序中明确选择 `WCH USBX Audio 1.0`（VID/PID 为 `1A86:FE30`）。打开录音后，板端应报告切换到 Alt 1，`g_frames_done` 每秒增加约 1000，`g_empty_frames` 记录长度异常的完成回调。
3. 检查录音中的 1 kHz 正弦信号。使用设备静音和音量控制时，信号应静音或改变幅度。关闭后重新打开录音，确认能再次获得连续音频。只看到 USB 设备枚举无法证明正在采样。

## 音频交付间隔实测

每秒传输 16,000 个 16 位单声道采样点，PCM 数据率为 **32,000 B/s（0.256 Mbps）**。USB 端点每 1 ms 发送 16 个采样点。缩短主机缓冲周期会让应用更频繁地收到数据，采样率和每秒传输的字节数保持不变。

H417 的 P2 高速口经集线器连接 Windows 11，使用 WASAPI 独占事件模式。测试沿用板上固件，未重新烧录或回读。下表由临时计时版上位机采集，在每次音频事件唤醒后读取性能计数器，统计相邻两次有效数据交付的间隔。P50 为中位数，P99 为第 99 百分位数。

| 请求周期 | 采集时长 | 间隔样本数 | P50（ms） | P99（ms） | 最大值（ms） |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 40 ms | 60 s | 1,500 | 40.0035 | 40.3594 | 40.8283 |
| 10 ms | 30 s | 3,000 | 9.9977 | 10.4015 | 10.6469 |
| 5 ms | 30 s | 6,000 | 5.0026 | 5.3901 | 6.1899 |
| 3 ms | 10 s | 3,333 | 3.0002 | 3.2423 | 3.8699 |
| 3 ms | 60 s | 20,000 | 3.0012 | 3.3682 | 3.9020 |

五轮都未发现错样、采样位置跳变或断流。3 ms 的 60 秒测试每次交付 48 个采样点，共校验 960,047 个有效采样点。从调用 `Start` 到首次收到数据为 22.35 ms。表中只统计后续交付间隔，不能据此推算 USB 逐包抖动或端到端延迟。

这台电脑的音频驱动报告[独占模式最小周期](https://learn.microsoft.com/en-us/windows/win32/api/audioclient/nf-audioclient-iaudioclient-getdeviceperiod)为 3 ms。申请 1 ms 或 2 ms 时，WASAPI 初始化返回 `AUDCLNT_E_INVALID_DEVICE_PERIOD`（`0x88890020`），未开始采集。换电脑或驱动后需重新查询。

仓库中的[上位机](../../host/iso_media.cpp)和[测试脚本](../../../../tests/usbx/suite/run.py)按 40 ms（640 点）检查。命令行的 `--profile` 只选择轮次和时长，不能切换到表中的短周期。

## 注意事项

- Windows 上逐点检查波形时，可用 WASAPI 独占事件模式，按 16 kHz 单声道申请 40 ms 缓冲（640 点）。收到事件后复制数据并立即释放缓冲，再做比对。检查相邻两包的采样位置是否连续。测试音每 16 点重复，少掉一个完整周期时，单看波形可能发现不了。
- 若开头有一小段正弦波，随后出现一段零值，记下 Windows 实际分配的缓冲长度和首包位置。实测一台电脑的直连口在独占轮询模式下出现过这个现象。切换为事件通知后，从首次交付的缓冲开始比对，未再出现这段零值。
- 描述符通过 IAD 将接口 0（Audio Control）和接口 1（Audio Streaming）绑定至同一个 `UX_DEVICE_CLASS_AUDIO` 实例。
- Audio Control 的信号链依次为麦克风输入端子、提供静音与音量控制的 Feature Unit、USB Streaming 输出端子。
