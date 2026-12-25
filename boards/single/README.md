<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核通用板启动和故障记录。 -->

# 单核通用板

- [boot.c](boot.c) 包含固件版本串、`main`、`wch_panic()` 和 C 库堆边界检查。原厂复位代码完成后核对系统频率，再进入 ThreadX。发生故障时保留错误并关中断停机。[C 库堆](../../docs/single.md#需要使用-malloc-时)默认预留 0 字节。
- [platform.h](platform.h) 声明板级启动函数和供调试器查看的状态量。

示例不初始化 LED 和串口。要加板子自己的外设，请先核对晶振和引脚，再从这里扩展。时钟来源、节拍选择和故障码见[单核移植说明](../../docs/single.md)。
