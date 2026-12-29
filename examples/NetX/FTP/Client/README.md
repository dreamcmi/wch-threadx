<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo FTP Client 示例说明。 -->

# NetX Duo FTP Client（`NetX/FTP/Client`）

## 示例功能

演示 NetX Duo FTP Client 在被动模式（PASV）下登录远端 FTP 服务端（默认 `192.168.41.8:21`）、拉取目录列表、上传 `demo.txt` 文件、回读 `demo.txt` 并优雅断开连接的完整流程。

## 主要 API

- `nx_ftp_client_create()` / `nx_ftp_client_delete()`
- `nx_ftp_client_passive_mode_set()`
- `nx_ftp_client_connect()` / `nx_ftp_client_disconnect()`
- `nx_ftp_client_directory_listing_get()` / `nx_ftp_client_directory_listing_continue()`
- `nx_ftp_client_file_open()` / `nx_ftp_client_file_write()` / `nx_ftp_client_file_read()` / `nx_ftp_client_file_close()`

## 依赖组件

- ThreadX
- NetX Duo + `ftp_client` Addon

## 必要配置宏

- `NX_IP_PERIODIC_RATE`

## 硬件要求

- 在主机 `192.168.41.8:21` 运行支持匿名读写与 PASV 的测试 FTP 服务端。双板直连时，客户端保留默认地址 `192.168.41.7`，另一块板按[服务端双板配置](../Server/README.md#双板直连)使用 `192.168.41.8`。两端均需使用 ETH 驱动。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-ftp-cli --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/FTP/Client
cmake --build build/examples/nx-ftp-cli

cmake --preset dual-release -DWCH_EXAMPLE=NetX/FTP/Client
cmake --build --preset dual-release
```

## 预期运行结果

- 目录列表以 `NX_FTP_END_OF_LISTING` 结束后打印字节数。上传收到服务端成功响应后打印 `upload demo.txt status=0x0`，失败时跳过回读。
- 收到 `NX_FTP_END_OF_FILE`、关闭成功且 48 字节内容与上传数据逐字节相同时，打印 `download demo.txt done (48 B, verified)`。超时、截断或数据不符会报告失败。

## 注意事项

- `nx_ftp_client_file_write()` 返回成功时包所有权归协议栈；失败时调用者必须释放数据包。读取目录列表与文件内容时，每收到非空 `NX_PACKET` 均须调用 `nx_packet_release()`。
