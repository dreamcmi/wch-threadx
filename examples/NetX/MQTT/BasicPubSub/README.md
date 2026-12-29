<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo MQTT 基础发布与订阅示例说明。 -->

# NetX Duo MQTT 基础发布与订阅（`NetX/MQTT/BasicPubSub`）

## 示例功能

演示 NetX Duo MQTT 3.1.1 客户端的核心工作流程：创建客户端、注册接收通知回调、连接局域网 MQTT Broker（默认 `192.168.41.8:1883`）、订阅控制主题 `wch/demo/cmd`、每 2 秒向 `wch/demo/telemetry` 发布 JSON 遥测数据并读取收到的下行消息。

## 主要 API

- `nxd_mqtt_client_create()`
- `nxd_mqtt_client_receive_notify_set()`
- `nxd_mqtt_client_connect()` / `nxd_mqtt_client_disconnect()`
- `nxd_mqtt_client_subscribe()` / `nxd_mqtt_client_publish()`
- `nxd_mqtt_client_message_get()`

## 依赖组件

- ThreadX
- NetX Duo + `mqtt` Addon

## 必要配置宏

- `NXD_MQTT_SOCKET_TIMEOUT`（`cmake/netx-addons.cmake` 设为 `NX_IP_PERIODIC_RATE`）
- `NX_IP_PERIODIC_RATE`

## 硬件要求

- 在主机 `192.168.41.8` 启动 Mosquitto 或 EMQX Broker（监听 1883 端口，允许匿名接入），使用 `mosquitto_sub -t "wch/demo/#"` 观察上报，并用 `mosquitto_pub -t "wch/demo/cmd" -m "led=1"` 向设备下发消息。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-mqtt-basic --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/MQTT/BasicPubSub
cmake --build build/examples/nx-mqtt-basic

cmake --preset dual-release -DWCH_EXAMPLE=NetX/MQTT/BasicPubSub
cmake --build --preset dual-release
```

## 预期运行结果

- 连上 Broker 后先打印 `SUBSCRIBE sent wch/demo/cmd id=...`，再等相同报文编号的 `SUBACK received`。2 秒内没有应答会断开重连。收到应答后每 2 秒打印 `published #N -> wch/demo/telemetry`。
- 当前 NetX Duo 的应答通知仅提供报文类型和编号。请再向 `wch/demo/cmd` 发布一条消息，确认设备打印 `rx topic=wch/demo/cmd payload=...`，验证订阅实际生效。

## 注意事项

- `nxd_mqtt_client_receive_notify_set()` 回调在 MQTT 内部线程上下文调用，示例通过事件标志通知应用线程调用 `nxd_mqtt_client_message_get()`，避免递归重入和栈深度过大。
- [接收与应答辅助函数](../../common/nx_example_mqtt.h)支持 63 字节主题、512 字节正文，日志显示正文前 16 字节和总长度。可依次发送 128、512、513 字节的文本和一条短命令。前两条正常接收，第三条打印 `rx oversize dropped`，随后短命令仍可收到。
- 本版本 `message_get` 遇到超限消息会保留队首。辅助函数在 MQTT 互斥量保护下只移除这一条并释放数据包。升级 NetX Duo 时需复核队列结构和 ACK 回调字段。
