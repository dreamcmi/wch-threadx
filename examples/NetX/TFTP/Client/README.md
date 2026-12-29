<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo TFTP Client 示例说明。 -->

# NetX Duo TFTP Client（`NetX/TFTP/Client`）

## 示例功能

示例向 UDP 69 端口发起写请求（WRQ）并上传 `tftp_demo.txt`，随后发起读请求（RRQ），读至 `NX_TFTP_END_OF_FILE` 并逐字节校验长度和内容。

## 主要 API

- `nx_tftp_client_create()`
- `nx_tftp_client_file_open()` / `nx_tftp_client_file_close()`
- `nx_tftp_client_packet_allocate()`
- `nx_tftp_client_file_write()` / `nx_tftp_client_file_read()`
- `nx_tftp_client_error_info_get()`

## 依赖组件

- ThreadX
- NetX Duo + `tftp_client` Addon

## 必要配置宏

- `NX_IP_PERIODIC_RATE`

## 硬件要求

- 在主机 `192.168.41.8:69` 启动允许读写的 TFTP 服务端。双板直连时，客户端保留默认地址 `192.168.41.7`，另一块板按[服务端双板配置](../Server/README.md#双板直连)使用 `192.168.41.8`。两端均需使用 ETH 驱动。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-tftp-cli --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/TFTP/Client
cmake --build build/examples/nx-tftp-cli

cmake --preset dual-release -DWCH_EXAMPLE=NetX/TFTP/Client
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮传输后等待约 3 秒。写入和关闭成功后打印 `TFTP write tftp_demo.txt ... status=0x0`。读到文件末尾、关闭成功且内容与上传数据相同才打印 `TFTP read complete (52 B, verified)`。超时、长度或内容不符会报告失败。

## 注意事项

- TFTP 写包须通过 `nx_tftp_client_packet_allocate()` 分配以预留 4 字节 TFTP 数据块头偏移；单次写入长度不得超过 `NX_TFTP_FILE_TRANSFER_MAX`（512 字节）。
- `nx_tftp_client_file_read()` 返回 `NX_TFTP_END_OF_FILE` 时仍可能通过 `rx_pkt` 返回最后一片不足 512 字节的数据，务必先处理再释放该数据包。
