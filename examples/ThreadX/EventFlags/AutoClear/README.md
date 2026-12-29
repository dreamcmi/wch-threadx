<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 事件标志自动清除与保留模式对比示例说明。 -->

# ThreadX 事件标志自动清除与保留对比（`ThreadX/EventFlags/AutoClear`）

## 示例功能

在同一事件标志组上逐项对比四种读取选项的精确行为并通过断言核验：

1. `TX_OR`：满足任一请求位即返回，**保留**全部标志位；
2. `TX_OR_CLEAR`：返回清除前快照，**仅清除 `requested_flags` 对应的位**，保留其他位；
3. `TX_AND`：全部请求位满足时返回，**保留**全部标志位；
4. `TX_AND_CLEAR`：返回清除前快照，**仅清除 `requested_flags` 对应的位**，未请求的位（`BIT_C`）保持不变。

## 主要 API

- `tx_event_flags_create()`
- `tx_event_flags_set()`
- `tx_event_flags_get()`（`TX_OR` / `TX_OR_CLEAR` / `TX_AND` / `TX_AND_CLEAR`）
- `tx_event_flags_info_get()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）

## 硬件要求

无特殊外设要求，支持全部单核及双核目标（仅 1 个应用线程）。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-ef-clear --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/EventFlags/AutoClear
cmake --build build/examples/tx-ef-clear

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/EventFlags/AutoClear
cmake --build --preset dual-release
```

## 预期运行结果

- 每 500 ms 完成一轮全部 4 种模式的断言验证并输出残留位 `rem=0x04`（即仅保留未请求的 `BIT_C`）：
  `[00000000][I][TX_EF_CLEAR] round=1 verified TX_OR/TX_OR_CLEAR/TX_AND/TX_AND_CLEAR (rem=0x04)`

## 注意事项

- 常见误解：`TX_OR_CLEAR` / `TX_AND_CLEAR` **不会**清空全部 32 位，而只清除调用参数 `requested_flags` 中为 1 的那些位。
- 当需要广播唤醒**多个**等待线程时，应使用不带 `_CLEAR` 的 `TX_OR` / `TX_AND`（若首个被唤醒的高优先级线程使用了 `_CLEAR`，后续等待线程可能因标志已被清除而无法唤醒）。
