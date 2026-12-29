<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 互斥量保护共享复合数据结构示例说明。 -->

# ThreadX 互斥量保护共享复合数据（`ThreadX/Mutex/SharedResource`）

## 示例功能

演示使用 `TX_MUTEX` 保护跨线程共享的多字段复合结构体 `SensorRecord`（包含序号、温度、电压及异或校验字）。中优先级写线程故意在写入部分字段后休眠 20 ms 放大抢占窗口，高优先级读线程每 50 ms 加锁拷贝整帧快照并在锁外校验 `checksum`，验证全程零撕裂读（`torn=0`）。

## 主要 API

- `tx_mutex_create()`（使用 `TX_INHERIT`）
- `tx_mutex_get()`
- `tx_mutex_put()`
- `tx_thread_sleep()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）
- `TX_ENABLE_STACK_CHECKING`（可选，本仓默认开启）

## 硬件要求

无特殊外设要求，支持全部单核及双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-mtx-res --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Mutex/SharedResource
cmake --build build/examples/tx-mtx-res

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Mutex/SharedResource
cmake --build --preset dual-release
```

## 预期运行结果

- 每完成 4 次一致性校验输出一条快照摘要，全程不触发任何校验断言失败：
  `[00000170][I][TX_MTX_RES] verified=4 seq=2 temp=24100mC volt=3260mV torn=0`
- `example_count` 随通过校验的读取次数持续递增。

## 注意事项

- 即使在 32 位 MCU 上单个 32 位字读写可能是原子的，多字段结构体依然存在非原子撕裂风险，必须使用互斥量或消息队列保证整体一致性。
- 持锁期间应尽量只做快速的内存读写与快照拷贝，将耗时的格式化日志或计算逻辑放到 `tx_mutex_put()` 之后执行（本例写线程持锁休眠仅用于教学放大竞争窗口）。
