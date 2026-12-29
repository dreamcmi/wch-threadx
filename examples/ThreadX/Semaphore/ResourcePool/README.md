<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 计数信号量资源池管理示例说明。 -->

# ThreadX 计数信号量管理多实例资源池（`ThreadX/Semaphore/ResourcePool`）

## 示例功能

演示使用计数信号量管理多实例有限硬件/逻辑资源槽位（如 2 个 DMA 通道或 2 个缓冲槽位）：信号量初始化为槽位总数 `2`，3 个工作线程并发调用 `pool_acquire()` 申请槽位；前 2 个线程立即获得槽位 0 与槽位 1，第 3 个线程自动挂起等待，直到任意持有者调用 `pool_release()` 归还槽位后立即唤醒接手。配合互斥量 `g_slot_table_mutex` 保护槽位元数据表，确保并发分配严格一致。

## 主要 API

- `tx_semaphore_create()`（初值设为 `POOL_SLOTS`）
- `tx_semaphore_get()` / `tx_semaphore_put()` / `tx_semaphore_info_get()`
- `tx_mutex_create()` / `tx_mutex_get()` / `tx_mutex_put()`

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
cmake -G Ninja -B build/examples/tx-sem-pool --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Semaphore/ResourcePool
cmake --build build/examples/tx-sem-pool

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Semaphore/ResourcePool
cmake --build --preset dual-release
```

## 预期运行结果

- 3 个工作线程轮流申请和释放 2 个槽位，任意时刻 `active <= 2`，第 3 个线程可见约 150 ms 的阻塞等待：
  `[00000000][I][TX_SEM_POOL] worker=1 acquired slot=0 (wait=0ms free=1 active=1)`
  `[00000000][I][TX_SEM_POOL] worker=2 acquired slot=1 (wait=0ms free=0 active=2)`
  `[00000150][I][TX_SEM_POOL] worker=1 released slot=0 (total_ops=1)`
  `[00000150][I][TX_SEM_POOL] worker=3 acquired slot=0 (wait=150ms free=0 active=2)`
- `example_count` 随资源归还总次数递增。

## 注意事项

- 归还资源时必须**先更新槽位元数据表为空闲，再调用 `tx_semaphore_put()`**；若顺序颠倒，被唤醒的高优先级线程可能看到槽位表尚未清空。
- 计数信号量负责限流与等待队列，互斥量负责槽位表短临界区保护，二者配合是 RTOS 资源池管理的标准范式。
