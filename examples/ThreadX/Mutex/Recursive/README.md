<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 递归互斥量示例说明。 -->

# ThreadX 递归互斥量与嵌套计数（`ThreadX/Mutex/Recursive`）

## 示例功能

演示 ThreadX 互斥量原生支持同一线程递归获取的特性：持有线程通过 3 层嵌套调用反复执行 `tx_mutex_get()`，借助 `tx_mutex_info_get()` 实时核验所有权嵌套计数 `count` 依次增至 `1 -> 2 -> 3`，并在逐层 `tx_mutex_put()` 期间验证只要 `count > 0` 其他线程仍收到 `TX_NOT_AVAILABLE`，直到第 3 次解锁使 `count` 归 `0` 后其他线程才可成功加锁。

## 主要 API

- `tx_mutex_create()`
- `tx_mutex_get()` / `tx_mutex_put()`
- `tx_mutex_info_get()`（读取 `count` 与 `owner`）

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
cmake -G Ninja -B build/examples/tx-mtx-rec --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Mutex/Recursive
cmake --build build/examples/tx-mtx-rec

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Mutex/Recursive
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮打印 3 层进入与退出时的嵌套计数轨迹，最后验证对端线程获取成功：
  `[00000030][I][TX_MTX_REC] === round=1 ===`
  `[00000030][I][TX_MTX_REC]   enter depth=1 -> owner=self count=1`
  `[00000030][I][TX_MTX_REC]   enter depth=2 -> owner=self count=2`
  `[00000030][I][TX_MTX_REC]   enter depth=3 -> owner=self count=3`
  `[00000030][I][TX_MTX_REC]   leave depth=3 -> count=2 unlocked=0`
  `[00000030][I][TX_MTX_REC]   leave depth=2 -> count=1 unlocked=0`
  `[00000030][I][TX_MTX_REC]   leave depth=1 -> count=0 unlocked=1`
- `example_count` 每轮递增 1。

## 注意事项

- ThreadX 的 `TX_MUTEX` **无需额外标志即默认可重入**；每次 `tx_mutex_get()` 必须与一次 `tx_mutex_put()` 严格配对，少调一次就会导致锁永久无法释放。
- 相比之下，二值信号量若由同一线程重复 `tx_semaphore_get()` 会立刻自我死锁，这是互斥量与信号量的核心区别之一。
