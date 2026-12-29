<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX Audio 1.0 音频流设备示例说明。 -->

# USBX Audio 1.0 音频设备（`USBX/Device/Audio`）

## 示例功能

基于 Eclipse ThreadX USBX 官方 Audio 1.0（UAC 1.0）设备类实现标准 USB 麦克风设备：完整定义 AC 控制接口（Input Terminal + Feature Unit + Output Terminal）与 AS 流接口（Alt 0 零带宽 / Alt 1 等时上行），支持静音、音量与采样率控制请求处理，并在激活流后按 16 kHz / 16-bit 单声道 PCM 写入 1 kHz 正弦测试帧。

等时音频流使用 CH32H417 的 P1 全速接口。主机选择 Alt 1 后，工作线程预填 4 帧，再启动 USBX 写线程。每次等时 IN 完成后，回调唤醒工作线程补充 1 帧。每帧包含 16 个采样点，共 32 字节，传输周期为 1 ms。主声道音量可在 −16 至 0 dB 之间按 1 dB 步进调整，初始为 −2 dB。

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
- `UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH=512`（由 `cmake/usbx.cmake` 自动配置）
- `WCH_USBFS_ISO_IN`（由 `cmake/dual/usbx.cmake` 在 H417 USBFS 音视频构建中开启）

## 硬件要求

- CH32H417QEU6 的 P1 使用 [USBFS 等时 IN](../../../../ports/usbx/usbfs/README.md#等时-in)，端点为 `0x81`。
- H417 P1 已通过主机端取流和波形比对。输入来自固件生成的测试信号，未验证外接麦克风或全部控制请求。
- V317 及 H417 P2 的驱动尚未实现等时端点，不能用这些接口验证录音。

## 初始化及运行方法

```powershell
# CH32V317 编译验证
cmake -G Ninja -B build/examples/ux-audio-v317 --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v317wcu6 -DWCH_USBX_PORT=FS -DWCH_EXAMPLE=USBX/Device/Audio
cmake --build build/examples/ux-audio-v317

# CH32H417 P1
cmake --preset dual-usbx-fs -B build/examples/ux-audio-h417 -DWCH_EXAMPLE=USBX/Device/Audio
cmake --build build/examples/ux-audio-h417 --target v3f
```

## 预期运行结果

1. 烧录 V3F 镜像后将 P1 接到主机。板端输出 `USBX Audio 1.0 registered (16000 Hz mono PCM)`。
2. 在录音程序中明确选择 `WCH USBX Audio 1.0`（VID/PID 为 `1A86:FE30`）。打开录音后，板端应报告切换到 Alt 1，`g_frames_done` 每秒增加约 1000，`g_empty_frames` 记录长度异常的完成回调。
3. 检查录音中的 1 kHz 正弦信号。使用设备静音和音量控制时，信号应静音或改变幅度。关闭后重新打开录音，确认能再次获得连续音频。只看到 USB 设备枚举无法证明正在采样。

## 注意事项

- 描述符通过 IAD 将接口 0（Audio Control）和接口 1（Audio Streaming）绑定至同一个 `UX_DEVICE_CLASS_AUDIO` 实例。
