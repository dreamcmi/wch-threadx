<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo HTTP GET 与 POST 客户端示例说明。 -->

# NetX Duo HTTP GET/POST 客户端（`NetX/HTTP/GetPost`）

## 示例功能

演示 NetX Web HTTP Client 发起标准 HTTP/1.1 `GET /index.html` 与带自定义 `Content-Type: application/json` 头部及 JSON 正文的 `POST /api/report` 请求，并通过响应头回调与流式正文读取接口完整解析响应。

## 主要 API

- `nx_web_http_client_create()` / `nx_web_http_client_delete()`
- `nx_web_http_client_response_header_callback_set()`
- `nx_web_http_client_get_start()`
- `nx_web_http_client_connect()` / `nx_web_http_client_request_initialize()` / `nx_web_http_client_request_header_add()`
- `nx_web_http_client_request_send()` / `nx_web_http_client_request_packet_allocate()` / `nx_web_http_client_request_packet_send()`
- `nx_web_http_client_response_body_get()`

## 依赖组件

- ThreadX
- NetX Duo + `web_client` Addon

## 必要配置宏

- `NX_IP_PERIODIC_RATE`
- `WCH_NETX` 或 `WCH_NETX_USE_RAM_DRIVER`

## 硬件要求

- 在主机 `192.168.41.8:80` 启动同时支持 `GET /index.html` 和 `POST /api/report` 的服务。POST 接收 JSON `{"board":"wch","metric":42}`。两个接口均应返回 2xx 和非空正文，使用正确的 `Content-Length` 或分块传输。
- 仅测试 GET 时，可在含有 `index.html` 的目录运行 `python -m http.server 80`。该静态服务对 POST 返回 501，此时应看到 POST 失败日志。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-http-gp --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/HTTP/GetPost
cmake --build build/examples/nx-http-gp

cmake --preset dual-release -DWCH_EXAMPLE=NetX/HTTP/GetPost
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮依次执行 GET 和 POST，然后等待约 3 秒。响应头和正文预览会在读取过程中打印，只有完整读完非空正文才输出 `done` 和总字节数。HTTP 错误、超时、正文截断或为空时输出 `failed` 和已读字节数。

## 注意事项

- `nx_web_http_client_response_body_get()` 返回 `NX_WEB_HTTP_GET_DONE` 时也可能携带最后一片正文数据包，只要 `rx_pkt != NX_NULL` 就必须处理并调用 `nx_packet_release()`。
- 主包池单包负载须不少于 `NX_WEB_HTTP_CLIENT_MIN_PACKET_SIZE`（600 字节）。
