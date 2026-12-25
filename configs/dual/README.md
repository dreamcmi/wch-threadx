<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32H417 的 ThreadX 用户配置与节拍定时器选择。 -->

# H4 双核配置（`configs/dual/`）

V3F 和 V5F 两个调度器共用这两个头文件，但编出来的镜像各自独立运行、互不共享内存对象：

- [tx_user.h](tx_user.h)：ThreadX 官方支持的用户配置钩子（由 `TX_INCLUDE_USER_DEFINE_FILE` 自动包含）。目前设了三项：
  - `TX_TIMER_TICKS_PER_SECOND = 1000UL`（1 ms 一个系统节拍，即 1 kHz）。
  - `TX_TIMER_THREAD_STACK_SIZE = 2048`（把系统定时器线程栈从默认的 1024 B 调大到 2 KiB，在单精度浮点模式和带回调的业务下更保险）。
  - `TX_ENABLE_STACK_CHECKING`（开启线程栈检查，创建线程时自动填色并在运行时查溢出，方便早期排错；量产追求极限性能时可以酌情关掉）。
- [wch_timers.h](wch_timers.h)：指定两核默认用哪个硬件 TIM 当系统节拍：
  - `WCH_V3F_TIM = 6`（TIM6）
  - `WCH_V5F_TIM = 7`（TIM7）
  - 优先占用最简单的基础定时器 TIM6 和 TIM7，把带 PWM、捕获和比较功能的通用/高级定时器留给应用业务。

## 怎么临时换节拍定时器

除了直接改 `wch_timers.h`，也可以在 CMake 配置时用命令行参数覆盖（命令行显式编号优先级高于头文件）：

```powershell
cmake --preset dual-release -DWCH_V3F_TIM=4 -DWCH_V5F_TIM=5
cmake --build --preset dual-release
```

可选编号范围是 2 到 7（TIM2～TIM7），两核不能选同一个编号，否则 CMake 和 `timer_select.h` 都会报错。切回读取 `wch_timers.h` 的默认设置，将两个参数改回 `auto` 即可：

```powershell
cmake --preset dual-release -DWCH_V3F_TIM=auto -DWCH_V5F_TIM=auto
```

改完定时器或 `tx_user.h` 里的任何宏之后，都要重新编译并跑一遍 `tools/check.py`；如果用 MRS3 工程，也要重新运行 `tools/mrs.py` 导出。
