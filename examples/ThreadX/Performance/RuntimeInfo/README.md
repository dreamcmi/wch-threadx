<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 运行信息查询示例说明。 -->

# ThreadX 运行信息查询（`ThreadX/Performance/RuntimeInfo`）

## 示例功能

演示在不开启额外性能统计宏的情况下，使用 ThreadX 内建的 `*_info_get()` API 在运行期动态查询常见内核对象的实时状态，适用于构建嵌入式 Shell 诊断命令与看门狗监控面板：

- `tx_thread_info_get()`：线程名称、当前状态、累计调度次数、优先级、抢占阈值与剩余时间片。
- `tx_queue_info_get()`：队列当前积压消息数、剩余槽位与挂起等待线程数。
- `tx_semaphore_info_get()`：信号量当前计数值与挂起线程数。
- `tx_byte_pool_info_get()`：字节池可用字节数、碎片块数与挂起线程数。

## 主要 API

- `tx_thread_info_get()`
- `tx_queue_info_get()`
- `tx_semaphore_info_get()`
- `tx_byte_pool_info_get()`

## 依赖组件

- ThreadX

## 必要配置宏

无特殊性能统计宏要求，默认配置即可使用。

## 硬件要求

无特殊外设要求，支持全部单核及双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-perf-rtinfo --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Performance/RuntimeInfo
cmake --build build/examples/tx-perf-rtinfo

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Performance/RuntimeInfo
cmake --build --preset dual-release
```

## 预期运行结果

- 每 400 ms 输出一次四类内核对象的实时快照：
  ```text
  [00000400][I][TX_RTINFO] === snapshot #1 ===
  [00000400][I][TX_RTINFO]   thread[worker]: state=SLEEP runs=5 prio=10 thresh=10 slice=10
  [00000400][I][TX_RTINFO]   queue[work_q]:  enq=2 avail=6 susp=0
  [00000400][I][TX_RTINFO]   sem[work_sem]:    count=1 susp=0
  [00000400][I][TX_RTINFO]   pool[work_pool]:   avail=320 B frags=3 susp=0
  ```

## 注意事项

- `*_info_get()` 的所有输出指针参数均支持传入 `TX_NULL`，仅查询关心的字段以减少栈变量占用。
- 获取对象名称指针时建议使用 `TX_NAME_CONST CHAR *` 类型，以同时兼容开启或关闭 `TX_ENABLE_CONST_NAMES` 的内核构建。
