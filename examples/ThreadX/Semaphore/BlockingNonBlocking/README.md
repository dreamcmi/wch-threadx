<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 信号量阻塞与非阻塞获取对比示例说明。 -->

# ThreadX 信号量阻塞与非阻塞获取（`ThreadX/Semaphore/BlockingNonBlocking`）

## 示例功能

在同一目标信号量上按轮次对比 3 种典型获取行为：
1. 空信号量调用 `tx_semaphore_get(&sem, TX_NO_WAIT)`：不挂起，0 ms 返回 `TX_NO_INSTANCE`；
2. 空信号量调用 `tx_semaphore_get(&sem, TX_WAIT_FOREVER)`：挂起让出 CPU，120 ms 后收到释放立即返回 `TX_SUCCESS`；
3. 已有可用令牌时调用 `tx_semaphore_get(&sem, TX_NO_WAIT)`：0 ms 立即返回 `TX_SUCCESS`。

## 主要 API

- `tx_semaphore_create()`
- `tx_semaphore_get()`（`TX_NO_WAIT` 与 `TX_WAIT_FOREVER`）
- `tx_semaphore_put()`
- `tx_time_get()`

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
cmake -G Ninja -B build/examples/tx-sem-bnb --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Semaphore/BlockingNonBlocking
cmake --build build/examples/tx-sem-bnb

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Semaphore/BlockingNonBlocking
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮同时打印三种路径的状态码与耗时：
  `[00000170][I][TX_SEM_BNB] round=1 empty+NW=TX_NO_INSTANCE(0ms) blk=TX_SUCCESS(120ms) ready+NW=TX_SUCCESS(0ms)`
- `example_count` 每轮递增 1。

## 注意事项

- 在中断服务程序（ISR）和软件定时器回调中若调用 `tx_semaphore_get()`，等待参数**必须**为 `TX_NO_WAIT`，否则将触发非法上下文调用错误（`TX_WAIT_ERROR`）。
- 切勿在线程中用 `while (tx_semaphore_get(&sem, TX_NO_WAIT) != TX_SUCCESS) {}` 死循环轮询，应使用 `TX_WAIT_FOREVER` 或带有限超时的等待方式让出 CPU。
