<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核分场景极简示例说明与构建方法。 -->

# 单核示例（`examples/single/`）

单核示例按功能拆分为 4 个独立文件，全部只做最简演示，可直接复制改写为自己的业务入口。所有示例均维护全局 `volatile ULONG example_count`（每 100 ms 加 1，即每秒加 10），不依赖串口或 LED。

| `-DWCH_EXAMPLE=` | 源文件 | 说明 | 适用型号 |
| --- | --- | --- | --- |
| `basic`（纯 M 默认） | [basic.c](basic.c) | 1 个线程周期 `tx_thread_sleep(100)` 递增计数 | 全部 159 个单核型号（含 2 KiB RAM） |
| `timer` | [timer.c](timer.c) | 周期软件定时器（100 ms）释放信号量唤醒工作线程 | 全部 159 个单核型号（含 2 KiB RAM） |
| `queue` | [queue.c](queue.c) | 发送线程每 100 ms 入队，高优先级接收线程取出更新计数 | RAM > 2 KiB 的单核型号 |
| `user_mode`（M/U 默认） | [user_mode.c](user_mode.c) | U 态发送线程经 `wch_u_sleep` + `wch_u_queue_send` 上报，M 态线程接收 | 支持 U 态的单核型号（需 `-DWCH_USER_MODE=ON`） |

`WCH_EXAMPLE` 默认为 `auto`：纯 M 构建自动选 `basic.c`，开启 `-DWCH_USER_MODE=ON`（或使用 `single-user` 预设）时自动选 `user_mode.c`。各内核对 M/U 与 PMP 的硬件支持见 [M/U 与 PMP 速查](../../docs/user-mode.md)。

## 构建与切换示例

先按[根目录说明](../../README.md#先跑起来)准备工具。以下命令以 `ch32v307vct6` 为例，修改 `$chip` 即可切到 `ch32v003f4p6`、`ch592f` 等[已登记型号](../../manifests/targets.json)；追加 `-DWCH_EXAMPLE=timer` 或 `-DWCH_EXAMPLE=queue` 即可切换示例：

```powershell
$chip = "ch32v307vct6"
$out = "build/examples/$chip-release"
python tools/fetch.py --target $chip
cmake --preset single-release -B $out -DWCH_TARGET=$chip
cmake --build $out
python tools/check.py $out --target $chip
python tools/flash.py $out single --plan
python tools/mrs.py $out
```

切换其他示例建议改用独立构建目录，例如：

```powershell
cmake --preset single-release -B build/examples/$chip-queue -DWCH_TARGET=$chip -DWCH_EXAMPLE=queue
cmake --build build/examples/$chip-queue
```

体验 M/U 混合态（含硬件 PMP，V4B/V3B 无硬件 PMP 时追加 `-DWCH_PMP=OFF`）：

```powershell
cmake --preset single-user -B build/examples/$chip-user -DWCH_TARGET=$chip
cmake --build build/examples/$chip-user
python tools/check.py build/examples/$chip-user --target $chip
```

目录内会生成 `single.elf`、`single.bin`、`device/` 和（运行 `mrs.py` 后的）`mrs3/`。只用 CMake 时可以跳过 `mrs.py`。

## 怎么看运行结果

使用调试器时只需接好对应板子的调试口、供电和地线，先确认丝印、工作电压和[时钟要求](../../docs/single.md)。

- `wch_fault` 正常为 0，`wch_timer_hz` 为启动时核对过的时钟频率。
- 放开运行 1 秒再暂停，`wch_ticks` 应约增加 1000，`example_count` 应约增加 10（调试器暂停时间不计入）。
- 默认使用内核 SysTick 作为时基（`WCH_TIM=auto` / `systick`）；启用 SysTick 时禁止在内核启动后调用原厂 SDK 的 SysTick 延时函数（`Delay_Init` / `Delay_Us` / `Delay_Ms`，CH569 含 `mDelayuS` / `mDelaymS`），任务延时请用 `tx_thread_sleep()`，或传 `-DWCH_TIM=<硬件定时器编号>` 切回硬件 TIM/TMR。
- 计数停了，先查 [启动和节拍排错](../../docs/single.md#运行不起来时先看哪儿)。
