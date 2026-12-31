<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX Video UVC 1.1 视频流设备示例说明。 -->

# USBX Video UVC 1.1 摄像头设备（`USBX/Device/Video`）

## 示例功能

[example.c](example.c) 使用 USBX Video（UVC 1.1）设备类，提供 Video Control 和 Video Streaming 两个接口。主机通过 `VS_PROBE_CONTROL` 和 `VS_COMMIT_CONTROL` 协商 160×120 YUY2 灰度条画面，每帧 38,400 字节。画面由固件生成，不需要外接摄像头。每个配置只声明一种帧率。

| 控制器和实际速率 | 端点 | 帧率 | `bInterval` | 端点最大包长 | 实际包长（含头） | 每帧包数 |
| --- | --- | ---: | ---: | ---: | --- | --- |
| USBFS，EP3 限 64 B | `0x83` | 1 fps | 1 | 64 B | 38 或 42 B | 1000 |
| USBFS，EP3 可发大包 | `0x83` | 5 fps | 1 | 256 B | 194 B | 200 |
| USBHS 降到全速时 | `0x81` | 5 fps | 1 | 256 B | 194 B | 200 |
| USBHS 高速 | `0x81` | 15 fps | 3 | 512 B | 286、290 或 294 B | 133、133、134 循环 |

全速每 1 ms 发一包，高速每 4 个微帧（0.5 ms）发一包。每包都有 2 字节 UVC 头，余下空间按 4 字节一组填入两个 YUY2 像素。全速 5 fps 需要每包发送 192 字节图像，64 字节端点装不下，因此保留分辨率并降至 1 fps。高速每秒能发 2000 包，分配给连续三帧的包数合计为 400，平均每秒 15 帧。

主机选择接口 1 的 Alt 1 时，工作线程先提交两包，再启动 USBX 写线程。每次传输完成后由回调唤醒工作线程补充一包。只有提交成功才推进帧偏移和 FID。切回 Alt 0 停止传输，下次开启从帧首重新发送。

## 图像数据率

每帧 YUY2 图像占 `160 × 120 × 2 = 38,400` 字节。按图像内容计算，1、5、15 fps 分别对应 0.3072、1.536、4.608 Mbps，不含每包的 2 字节 UVC 头。高速下平均每 0.5 ms 传 288 字节图像数据，约 66.7 ms 才组成一帧。

H417 P2 高速长测收到 4,500 帧，逐字节比对全部通过。首末帧时间戳相差 299.904 秒，中间有 4,499 个帧间隔，折合 15.001 fps，图像数据率约 4.608 Mbps。计算时使用帧时间戳，排除打开设备和关闭流的时间。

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
- `UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH` 和 `UX_SLAVE_REQUEST_DATA_MAX_LENGTH` 分别限制控制和数据请求的缓冲大小，默认各 512 字节。单核目标的 SRAM 不超过 12 KiB 时改为各 256 字节，视频设备的 USBX 内存池为 3456 字节，适用于上表两种 USBFS 配置。
- `WCH_USBX_ISO`（选择 Video 示例后由 [CMake](../../../../cmake/usbx.cmake) 开启）
- `WCH_USBFS_ISO_SMALL` 由构建脚本按控制器选择。CH5xx、CH643、CH32X033 和 CH32X035 的全速口及 V203、V208 的独立 USBD 使用这一配置，EP3 最大包长为 64 字节，帧率为 1 fps。USBHS 降到全速时仍使用 5 fps。

`UVC_ISO_MPS_FS`、`UVC_ISO_MPS_HS` 和对应的帧率用于配置描述符、Probe/Commit 和实际分包。USBFS 的两个负载缓冲各按全速最大包长分配。USBHS 为两种速率各提供一套描述符，两个缓冲均按高速最大包长分配。修改帧率或服务间隔时，编译器会检查最少包数的一帧能否装下完整图像。

## 硬件要求

按[等时传输的引脚与时钟表](../../../../ports/usbx/README.md#等时传输)选择设备口。完整型号支持的端口列在 [targets.json](../../../../manifests/targets.json) 的 `usbx_iso` 中。换开发板时按原理图核对 DM、DP 和晶振。

H417 评估板的 P2 和 P3 复用引脚，烧录时拔下 P2，校验后停止调试并断开 P3，再接 P2、复位，等待约 5 秒。V317 的 P4 和 P6 只接所选设备口，见[双口供电](../../../../boards/single/ch32v317/README.md#双口供电)。

H417 P1 全速和 P2 高速均已通过多次打开和灰度条逐字节比对。P2 用 V5F 运行时，保留[示例公共层](../../common/ux_example_common.h)对线程栈和 DMA 缓冲的分开分配。若画面停住，同时检查每包的实际长度和状态码。连续收到状态为成功的零长包时，主机仍在轮询，但没有收到视频数据。实测范围见[实板记录](../../../../docs/usbx.md#实板记录)。

## 初始化及运行方法

在 Windows 上逐帧检查灰度条或反复打开视频流，见 [USBX 等时测试工程](../../../../tests/usbx/README.md)。测试名为 `video`。

在仓库根目录运行。第一组命令以 V317 评估板的 P4 高速口为例，P6 全速口将 `$port` 改为 `FS`。其他单核板替换 `$part` 和 `$port`，每个型号和端口使用独立构建目录。烧录 `$out/single.bin`。

```powershell
$part = "ch32v317wcu6"
$port = "HS"
$out = "build/examples/ux-video-$part-$port"
python tools/fetch.py --target $part --usbx
cmake --preset single-release -B $out -DWCH_TARGET=$part -DWCH_USBX_PORT=$port -DWCH_EXAMPLE=USBX/Device/Video
cmake --build $out
```

H417 评估板用以下命令生成 P1 的 `v3f.bin`。改用 P2 时换成 `dual-usbx-hs` 预设，并使用新的构建目录。

```powershell
python tools/fetch.py --target ch32h417qeu6 --usbx
cmake --preset dual-usbx-fs -B build/examples/ux-video-h417 -DWCH_EXAMPLE=USBX/Device/Video
cmake --build build/examples/ux-video-h417 --target v3f
```

## 预期运行结果

1. 烧录所选镜像并连接对应设备口。板端输出 `USBX UVC 1.1 registered`，核对日志中的端点号与上表一致。
2. 在主机摄像头应用中选择 `WCH USBX Video UVC`（VID/PID 为 `1A86:FE31`），选择 160×120 YUY2 和上表对应的帧率。完成 Probe/Commit 并切换至 Alt 1 后应看到 8 条横向灰度带。板端 `g_payloads_done` 在全速下每秒增加约 1000，高速下约 2000。
3. 抓包检查每帧恰有一个 EOF，下一帧 FID 翻转。关闭并重新打开视频时，应从新帧开始输出。仅识别设备无法证明等时视频流正常。

## 注意事项

- 描述符通过 IAD 将接口 0（Video Control）与接口 1（Video Streaming）绑定至同一个 `UX_DEVICE_CLASS_VIDEO` 实例。
- 增删视频帧描述符时，须同步更新 `UVC_VS_CS_TOTAL_LEN` 与 `UVC_CONFIG_TOTAL_LEN`。只调整现有帧的宽高不会改变描述符长度。
