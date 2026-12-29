<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo HTTP 分块流式文件下载示例说明。 -->

# NetX Duo HTTP 分块流式下载（`NetX/HTTP/FileDownload`）

## 示例功能

演示如何在有限 RAM 的嵌入式 MCU 上使用 NetX Web HTTP Client 分块循环下载较大文件（如 OTA 固件 `/firmware.bin`）：逐片读取 `NX_PACKET` 载荷、实时更新 32 位增量 FNV-1a 校验和并立即释放数据包，仅用 128 字节栈缓冲即可处理任意大小的文件流。

## 主要 API

- `nx_web_http_client_get_start()`
- `nx_web_http_client_response_body_get()`
- `nx_packet_data_extract_offset()` / `nx_packet_release()`

## 依赖组件

- ThreadX
- NetX Duo + `web_client` Addon

## 必要配置宏

- `NX_IP_PERIODIC_RATE`
- `WCH_NETX` 或 `WCH_NETX_USE_RAM_DRIVER`

## 硬件要求

- 在主机 `192.168.41.8:80` 目录下放置测试文件 `firmware.bin` 并启动静态 HTTP 服务（如 `python -m http.server 80`）。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-http-dl --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/HTTP/FileDownload
cmake --build build/examples/nx-http-dl

cmake --preset dual-release -DWCH_EXAMPLE=NetX/HTTP/FileDownload
cmake --build --preset dual-release
```

## 预期运行结果

- 仅当收到正常结束状态且非空文件全部提取成功时，输出总字节数、非空分片数、耗时（ms）以及 32 位 FNV-1a 校验值 `fnv=0x...`。请与主机原文件的长度和校验值核对。
- 超时、提前断开、提取错误或空文件会输出告警，并在下一轮重新下载。本轮不会打印完整文件的校验值。

## 注意事项

- 下载过程中切勿缓存未释放的 `NX_PACKET`，每片消费（如写入 Flash 或计算摘要）后应立刻调用 `nx_packet_release()`，让协议栈及时滑动 TCP 接收窗口。
