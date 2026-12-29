<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 线程入口参数示例说明。 -->

# ThreadX 多实例线程与入口参数（`ThreadX/Thread/EntryInput`）

## 示例功能

演示如何让 3 个线程实例共用同一个入口函数 `shared_worker_entry()`，在 `tx_thread_create()` 时通过 `entry_input`（即 `thread_input`）传入各自独立的静态只读配置结构体指针，实现按不同周期（200 ms / 350 ms / 500 ms）和不同步长并发运行。

## 主要 API

- `tx_thread_create()`（使用 `entry_input` 传递配置地址）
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
cmake -G Ninja -B build/examples/tx-entry-in --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Thread/EntryInput
cmake --build build/examples/tx-entry-in

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Thread/EntryInput
cmake --build --preset dual-release
```

## 预期运行结果

- 启动时打印 3 个实例各自绑定的名称、周期与步长：
  `[00000000][I][TX_ENTRY_IN] instance[0]=fast period=200ms delta=1`
  `[00000000][I][TX_ENTRY_IN] instance[1]=mid period=350ms delta=5`
  `[00000000][I][TX_ENTRY_IN] instance[2]=slow period=500ms delta=10`
- 随后各实例按独立节奏输出累计值，`example_count` 随 `fast` 实例周期递增。

## 注意事项

- 通过 `thread_input` 传入指针时，指向的对象必须位于静态/全局存储区或长寿命内存池中，**严禁**传入 `example_init()` 等初始化函数的局部栈变量地址。
- 在 32 位 RISC-V 上 `ULONG` 与 `uintptr_t` 同为 32 位；若未来移植到 64 位架构，需改用索引或 ThreadX 64 位扩展指针接口。
