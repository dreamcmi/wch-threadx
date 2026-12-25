<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核 ThreadX 的内存分档和节拍配置。 -->

# 单核配置

[tx_user.h](tx_user.h) 设置 1000 Hz 系统节拍，所有档位都保留 `TX_ENABLE_STACK_CHECKING`。`WCH_RAM_KB` 来自料号清单。

| RAM 容量 | 中断栈 | 空闲栈 | 定时器执行位置 |
| --- | ---: | ---: | --- |
| 2 KiB | 384 B | 96 B | ISR，最小应用线程栈 384 B |
| 4～8 KiB | 640 B | 128 B | ISR，最小应用线程栈 512 B |
| 10 KiB 及以上 | 1536 B | 384 B | 独立定时器线程，栈 1280 B |

独立启动栈在 [memory()](../../tools/single/device.py) 划分。切换 `WCH_TIM` 见[节拍选择](../../docs/single.md#定时器怎么换)。加回调、用大局部变量或接入库后，都要重新检查栈余量。
