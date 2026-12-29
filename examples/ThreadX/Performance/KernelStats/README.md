<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 内核性能统计示例说明。 -->

# ThreadX 内核性能统计（`ThreadX/Performance/KernelStats`）

## 示例功能

演示如何开启并读取 ThreadX 内建的对象级与系统级性能统计计数器：

- 构造包含线程抢占/让出、信号量同步、队列收发、互斥量加锁及周期定时器到期的综合工作负载。
- 每 600 ms 采集并打印 `thread`、`semaphore`、`queue`、`mutex`、`timer` 的累计调度、挂起、抢占、反转/继承与到期统计数据。

## 主要 API

- `tx_thread_performance_info_get()` / `tx_thread_performance_system_info_get()`
- `tx_semaphore_performance_info_get()`
- `tx_queue_performance_info_get()`
- `tx_mutex_performance_info_get()`
- `tx_timer_performance_info_get()`

## 依赖组件

- ThreadX

## 必要配置宏

当 `WCH_EXAMPLE=ThreadX/Performance/KernelStats` 时，[cmake/threadx.cmake](../../../../cmake/threadx.cmake) 会自动为内核与全部编译单元统一开启以下宏（保持控制块内存布局完全一致）：

- `TX_THREAD_ENABLE_PERFORMANCE_INFO`
- `TX_SEMAPHORE_ENABLE_PERFORMANCE_INFO`
- `TX_MUTEX_ENABLE_PERFORMANCE_INFO`
- `TX_QUEUE_ENABLE_PERFORMANCE_INFO`
- `TX_EVENT_FLAGS_ENABLE_PERFORMANCE_INFO`
- `TX_BYTE_POOL_ENABLE_PERFORMANCE_INFO`
- `TX_BLOCK_POOL_ENABLE_PERFORMANCE_INFO`
- `TX_TIMER_ENABLE_PERFORMANCE_INFO`

## 硬件要求

无特殊外设要求，建议 RAM `>= 8 KiB` 的单核或双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-perf-kstats --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Performance/KernelStats
cmake --build build/examples/tx-perf-kstats

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Performance/KernelStats
cmake --build --preset dual-release
```

## 预期运行结果

- 每 600 ms 打印各类内核对象的累计性能统计指标：
  ```text
  [00000600][I][TX_KSTATS] === kernel stats #1 (shared=23) ===
  [00000600][I][TX_KSTATS]   thread[prod]: res=16 susp=15 sol_pre=15 irq_pre=0 rel=15
  [00000600][I][TX_KSTATS]   thread[sys]:  res=33 susp=32 idle_ret=... non_idle=...
  [00000600][I][TX_KSTATS]   sem[sync]:    puts=15 gets=15 susp=15 tmo=0
  [00000600][I][TX_KSTATS]   queue[data]:  sent=15 recv=15 empty_s=0 full_s=0
  [00000600][I][TX_KSTATS]   mutex[shrd]:  gets=30 puts=30 susp=0 inv=0 inh=0
  [00000600][I][TX_KSTATS]   timer[pulse]: act=1 react=11 deact=0 exp=12
  ```

## 注意事项

- 启用 `TX_*_ENABLE_PERFORMANCE_INFO` 会向对应控制块结构体追加计数成员，因此内核静态库、青稞端口和应用代码**必须使用完全一致的宏集合重新编译**。
- 若未定义这些宏，调用 `tx_*_performance_info_get()` 会返回 `TX_FEATURE_NOT_ENABLED`。
