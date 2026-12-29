<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo MQTT QoS/遗嘱消息/保留消息示例说明。 -->

# NetX Duo MQTT QoS、遗嘱与保留消息（`NetX/MQTT/QosWillRetain`）

## 示例功能

演示 MQTT 物联网设备在线状态与可靠性投递机制：在建连前配置 Last Will and Testament（遗嘱消息 `wch/device/status = "offline"`，带 `retain = NX_TRUE, QoS = 1`），上线后发布保留消息 `"online"`，随后周期同时演示 QoS 0 遥测与 QoS 1（确认 `PUBACK`）事件上报。

## 主要 API

- `nxd_mqtt_client_will_message_set()`
- `nxd_mqtt_client_connect()`
- `nxd_mqtt_client_publish()`（`retain = NX_TRUE/NX_FALSE`，`QoS = 0/1`）

## 依赖组件

- ThreadX
- NetX Duo + `mqtt` Addon

## 必要配置宏

- `NXD_MQTT_SOCKET_TIMEOUT`
- `NX_IP_PERIODIC_RATE`

## 硬件要求

- 在主机 `192.168.41.8:1883` 运行 MQTT Broker，订阅 `wch/#`；上线后新订阅者会立刻收到保留消息 `"online"`，直接给开发板断电或拔网线等待心跳超时后，Broker 会自动向订阅者推送遗嘱消息 `"offline"`。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-mqtt-qos --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/MQTT/QosWillRetain
cmake --build build/examples/nx-mqtt-qos

cmake --preset dual-release -DWCH_EXAMPLE=NetX/MQTT/QosWillRetain
cmake --build --preset dual-release
```

## 预期运行结果

- 连上 Broker 后先发送保留状态 `"online"`。收到对应报文编号的 PUBACK 后才开始周期发布。每轮先发送 QoS0 遥测和 QoS1 事件，再等待事件的 PUBACK，确认后打印 `QoS0 & QoS1(PUBACK) ok` 并休眠约 3 秒。
- `sent id=...` 表示已提交，`PUBACK received id=...` 表示收到应答。等候 2 秒仍未收到匹配的确认时，记录 `PUBACK missing` 并重连，该轮不会打印成功。

## 注意事项

- NetX Duo MQTT Client 支持 QoS 0 和 QoS 1，不支持 QoS 2（传入 QoS 2 会返回 `NXD_MQTT_QOS2_NOT_SUPPORTED`）。
- NetX Duo 断开连接时会清除遗嘱设置。示例每次调用 `nxd_mqtt_client_connect()` 前都重新设置遗嘱，复用静态主题和正文。可让 Broker 跳过一次 PUBACK，核对首次连接及重连的 CONNECT 标志均为 `0x2E`，遗嘱均为 `wch/device/status = offline`、QoS 1、保留消息。
- [应答辅助函数](../../common/nx_example_mqtt.h)使用当前 NetX Duo 的 ACK 回调和报文编号。示例只有一个应用线程负责发送，每次最多等待一条 QoS1 消息的确认。
