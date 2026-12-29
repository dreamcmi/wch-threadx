<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX Video UVC 1.1 视频流设备示例说明。 -->

# USBX Video UVC 1.1 摄像头设备（`USBX/Device/Video`）

## 示例功能

使用 USBX Video（UVC 1.1）设备类，提供 Video Control 和 Video Streaming 两个接口。主机通过 `VS_PROBE_CONTROL` 和 `VS_COMMIT_CONTROL` 协商 160×120 YUY2 灰度条画面，每帧 38,400 字节。帧率按实际总线速率选择。

| 总线 | 目标帧率 | 等时 IN 服务间隔 | 端点最大包长 | 每帧包数 |
| --- | ---: | ---: | ---: | ---: |
| 全速 | 5 fps | 1 ms | 256 B | 200 |
| 高速 | 15 fps | 0.5 ms | 512 B | 133、133、134 循环 |

全速 256 B 的端点每毫秒最多传输一包，无法容纳 15 fps 的原始图像。工作线程按服务周期分配整组 YUY2 像素，每组 4 字节，另加 2 字节负载头。主机选择 Alt 1 时，工作线程先提交两包，再启动 USBX 写线程。每次传输完成后由回调唤醒工作线程补充一包。只有提交成功才推进帧偏移和 FID。

在 CH32H417 的 P1 全速接口上，VS Input Header 和 Alt 1 描述符使用端点 `0x83`。EP3 通过 16 位发送长度寄存器提交超过 64 字节的等时包。每个服务周期发送 192 字节图像和 2 字节 UVC 头。高速描述符保留 15 fps，当前 USBHS 驱动尚无等时传输支持。

## 主要 API

- `ux_device_stack_class_register()`（注册 `ux_device_class_video_entry`）
- `ux_device_class_video_transmission_start()`
- `ux_device_class_video_write_payload_get()` / `ux_device_class_video_write_payload_commit()`
- `ux_device_class_video_write_thread_entry`

## 依赖组件

- ThreadX
- USBX（Device Core + Video UVC 类）

## 必要配置宏

- `UX_DEVICE_SIDE_ONLY`
- `UX_DEVICE_ENDPOINT_BUFFER_OWNER=0`
- `UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH=512`（由 `cmake/usbx.cmake` 自动设置）
- `WCH_USBFS_ISO_IN`（由 `cmake/dual/usbx.cmake` 在 H417 USBFS 音视频构建中开启）

## 硬件要求

- CH32H417QEU6 的 P1 使用 [USBFS 等时 IN](../../../../ports/usbx/usbfs/README.md#等时-in)。
- H417 P1 已在主机核对 160×120 YUY2、5 fps 的连续 10 帧，长度和灰度条内容一致。画面由固件合成，未接入摄像头传感器。
- V317 及 H417 P2 的驱动尚未实现等时端点，不能用这些接口验证取流。

## 初始化及运行方法

```powershell
# CH32V317 编译验证
cmake -G Ninja -B build/examples/ux-video-v317 --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v317wcu6 -DWCH_USBX_PORT=FS -DWCH_EXAMPLE=USBX/Device/Video
cmake --build build/examples/ux-video-v317

# CH32H417 P1
cmake --preset dual-usbx-fs -B build/examples/ux-video-h417 -DWCH_EXAMPLE=USBX/Device/Video
cmake --build build/examples/ux-video-h417 --target v3f
```

## 预期运行结果

1. 烧录 V3F 镜像后将 P1 接到主机。板端输出 `USBX UVC 1.1 registered (YUY2 160x120, EP=0x83)`。
2. 在主机摄像头应用中选择 `WCH USBX Video UVC`（VID/PID 为 `1A86:FE31`），选择 160×120 YUY2、5 fps。完成 Probe/Commit 并切换至 Alt 1 后应连续看到 8 条横向灰度带。板端 `g_payloads_done` 每秒增加约 1000。
3. 抓包检查每帧恰有一个 EOF，下一帧 FID 翻转。关闭并重新打开视频时，应从新帧开始输出。仅识别设备无法证明等时视频流正常。

## 注意事项

- 描述符通过 IAD 将接口 0（Video Control）与接口 1（Video Streaming）绑定至同一个 `UX_DEVICE_CLASS_VIDEO` 实例。
- 示例在构造配置描述符长度时附带 `_Static_assert` 静态校验，修改分辨率或帧描述符后须同步更新 `UVC_VS_CS_TOTAL_LEN` 与 `UVC_CONFIG_TOTAL_LEN`。
