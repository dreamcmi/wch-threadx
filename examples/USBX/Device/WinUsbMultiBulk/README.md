<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief H417 USBHS 七路 WinUSB 的接线、编译、管道分配和 Windows 收发方法。 -->

# WinUSB 七路批量回显

把 CH32H417QEU6 的 P2 接到电脑，Windows 会识别出一个 `WCH WinUSB 7 Channels` 设备。接口 0 有七对批量端点。写入哪一路，就从同一路读回原始字节。七路可以同时使用，数据里不用加通道号。

设备配置完成后，各路直接回显。WinUSB 没有 COM 号和 DTR。用串口助手按 DTR 开关回显，见[七路 CDC ACM](../../Composite/MultiCdc/README.md)。

## 编译和接线

在仓库根目录执行。依赖已备好时可跳过第一条。

```powershell
python tools/fetch.py --target ch32h417qeu6 --usbx
cmake --preset dual-usbx-multi-winusb
cmake --build --preset dual-usbx-multi-winusb
```

1. P2 与 P3 调试口共用 PB8、PB9。先拔掉 P2，再接 P3 和 LinkE。P1 留空。
2. 用[原厂工具](../../../../tools/README.md#用原厂工具烧录)把 `build/examples/dual-usbx-multi-winusb/v5f_pair.bin` 写到偏移 0 并回读校验。这个文件已包含 V3F 引导和 V5F 应用。单独运行 V3F 时选同目录的 `v3f.bin`。
3. 停止调试，断开板端 P3，把 P2 接到电脑，按一下 RESET。固件留出约 5 秒的调试时间，再启用 USBHS。下次烧录前先拔掉 P2。

## 在 Windows 上收发

使用 Python 3.9 或更新版本，无需安装第三方包。[channels.py](channels.py) 会加载同一仓库下的 [windows_usb.py](../../Performance/ThroughputBench/windows_usb.py)，请保留两者的相对位置。在仓库根目录执行。

```powershell
# 七路同时发送，每路使用不同的 513 字节数据
python examples/USBX/Device/WinUsbMultiBulk/channels.py

# 只给第 7 路发四个字节
python examples/USBX/Device/WinUsbMultiBulk/channels.py --channel 7 --hex "00 41 0D FF"

# 七路各传 4097 字节
python examples/USBX/Device/WinUsbMultiBulk/channels.py --size 4097
```

第二条命令在高速连接下应输出

```text
WinUSB  7 对批量端点  最大包长 512 B
通道 7  0x07 → 0x87  4 B  一致  00 41 0D FF
```

省略 `--channel` 会同时操作七路。指定时取 1～7。`--hex` 原样发送输入的字节，`--size` 按通道生成可重复的数据，两者只能选一个。每路每次允许 1～1048576 字节。脚本只显示前 16 字节，比较时检查全部内容。短传输、超时或内容不一致时返回非零退出码。

## 管道分配

方向以电脑为准。EP0 负责枚举和控制请求。

| 通道 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 写入 OUT | `0x01` | `0x02` | `0x03` | `0x04` | `0x05` | `0x06` | `0x07` |
| 读回 IN | `0x81` | `0x82` | `0x83` | `0x84` | `0x85` | `0x86` | `0x87` |

自己写上位机时只需打开一次设备。先给各路提交与发送长度相同的异步读请求，再提交写请求。固件每收一包就回一包，整包后不追加零长度包。比如发 512 字节就读 512 字节，若等满 1024 字节，读请求可能超时。一次写很多包又不读时，该路会等电脑取走当前包，其他通道仍可收发。

要给不同通道发不同内容，可在本目录下的 Python 程序中调用 `exchange()`。字典的键是通道号，值是要发的字节串。下面只用第 1、4、7 路。

```python
from channels import connect, exchange

messages = {1: b"hello", 4: bytes(range(256)), 7: bytes.fromhex("00 41 0D FF")}
with connect() as (dev, packet):
    received = exchange(dev, messages)
    for channel, data in received.items():
        print(channel, len(data), data == messages[channel])
```

## 固件和配置

- [example.c](example.c) 的 `FRAMEWORK` 同时生成高速和全速描述符，批量最大包长分别为 512 B 和 64 B。`activate()` 按端点地址配对，检查七对齐全后唤醒各路的 `echo_thread()`。每路有独立的线程、信号量和 512 字节 DMA 缓冲。V5F 的缓冲由 `UX_EX_DMA_ALIGN` 放入 `.usb_dma`。USBX 内存池另占 16 KiB。
- [cmake/usbx.cmake](../../../../cmake/usbx.cmake) 为本例设置 `UX_MAX_DEVICE_ENDPOINTS=14`，开启 `UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT` 和 `WCH_USBHS_TX_AF`，让同号 IN 和 OUT 分别保存请求。只用 EP1～EP7，不切换到 EP9～EP15。[ux_user.h](../../../../configs/ux_user.h) 默认的 `UX_DEVICE_ENDPOINT_BUFFER_OWNER=1` 让应用提供数据缓冲。
- [ux_winusb_ms.h](../../common/ux_winusb_ms.h) 提供 Microsoft OS 1.0 描述符，供 Windows 自动绑定 WinUSB。接口 GUID 为 `{F7ADB823-FFAC-4625-A5EA-28D0368F363A}`。脚本还会匹配 `1A86:FE64` 和序列号 `WCHWUSB701`，再检查 14 个端点。更改固件标识时同步修改 `channels.py` 的 `INSTANCE`。

脚本找不到设备时，先确认 P3 已断开、复位后已等待 5 秒，设备管理器中能看到上述设备。若提示拒绝访问或设备已被占用，关闭其他正在使用该接口的程序。七路共用一个独占打开的句柄。
