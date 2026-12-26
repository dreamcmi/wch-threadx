<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核构建输入与工程导出。 -->

# 单核构建准备

[prepare.py](prepare.py) 由 [CMake](../../cmake/single/target.cmake) 自动调用。它按完整料号选择启动文件、存储范围、时基路由和用户区尺寸，核对原厂 ZIP、源码及替换位置，在构建目录的 `device/` 中生成启动汇编、时钟代码（按需）、链接脚本、配置头和 `device.cmake`。原厂文件保持不变。

切换时基、ABI、堆或 PMP 用户区尺寸后，重新配置并构建。用[原厂工具](../README.md#用原厂工具烧录)写入 `single.bin`。移植验收时还要核对实际链接的向量、节拍入口和各区边界。

[导出 MRS3 工程](../README.md#导出-mounriver-studio-3mrs3工程)时，单核模板固定用 `-Os`，便于兼顾小容量芯片。CMake 的 Release 在 RAM 大于 8 KiB 时默认用 `-O3`。两者的二进制和栈用量可能不同，比较时要用各自的 ELF 和 BIN。
