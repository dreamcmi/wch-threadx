<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo MQTT 心跳保活与自动重连重订示例说明。 -->

# NetX Duo MQTT 断线恢复与自动重连（`NetX/MQTT/AutoReconnect`）

## 示例功能

示例启用 15 秒 Keepalive，通过 `nxd_mqtt_client_disconnect_notify_set()` 注册断线回调。Broker 重启、心跳超时或网线断开时会清理连接，重连后重新订阅。连续连接失败、提交订阅失败或等待订阅应答超时时，重试间隔按 1、2、4、8、16 秒增长。

## 主要 API

- `nxd_mqtt_client_disconnect_notify_set()`
- `nxd_mqtt_client_receive_notify_set()`
- `nxd_mqtt_client_connect()` / `nxd_mqtt_client_disconnect()`
- `nxd_mqtt_client_subscribe()` / `nxd_mqtt_client_publish()`

## 依赖组件

- ThreadX
- NetX Duo + `mqtt` Addon

## 必要配置宏

- `NXD_MQTT_SOCKET_TIMEOUT`
- `NX_IP_PERIODIC_RATE`

## 硬件要求

- 连接主机 `192.168.41.8:1883` 的 MQTT Broker 后，可重启 Broker 或插拔网线观察自动重连与自动重订主题。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-mqtt-recon --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/MQTT/AutoReconnect
cmake --build build/examples/nx-mqtt-recon

cmake --preset dual-release -DWCH_EXAMPLE=NetX/MQTT/AutoReconnect
cmake --build --preset dual-release
```

## 预期运行结果

- 断网或 Broker 关闭后日志输出 `disconnect callback fired, reconnecting...` 或 `ETH link lost`。
- 恢复后自动建立新会话并打印 `session #2 online, SUBSCRIBE sent wch/recon/cmd id=...`。收到同一编号的 `SUBACK received` 后开始周期发布。2 秒内未收到确认则断开重试。
- 应答通知只表明收到 SUBACK。请向 `wch/recon/cmd` 发送命令，确认日志出现 `rx topic=wch/recon/cmd`，验证重订阅已生效。

## 注意事项

- 使用 `clean_session = NX_TRUE` 时，Broker 不会保留旧会话订阅表，应用层每次重连成功后必须重新调用 `nxd_mqtt_client_subscribe()`。
- 与[基础收发示例](../BasicPubSub/README.md#注意事项)共用[消息处理代码](../../common/nx_example_mqtt.h)，主题最多 63 字节，正文最多 512 字节。超过上限时记录 `rx oversize dropped`，只丢弃当前消息，继续读取后续短命令。
