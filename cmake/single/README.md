<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核构建入口和镜像选择。 -->

# 单核构建

[target.cmake](target.cmake) 与 [user-mode.cmake](user-mode.cmake) 检查 `WCH_TIM`、整数模式以及按内核硬件能力划分的 `WCH_USER_MODE` / `WCH_PMP` / `WCH_USER_CODE_SIZE` / `WCH_USER_DATA_SIZE`（默认均关闭），调用 [prepare.py](../../tools/single/prepare.py) 生成启动文件、核级能力头与链接脚本，登记增量构建需要跟踪的原厂文件。

[images.cmake](images.cmake) 使用 `single_evt` 编译启动汇编和时钟代码，并按纯 M、M/U 无 PMP、M/U + PMP 与各类测试分文件装配独立源码（可通过 `-DWCH_EXAMPLE=<auto|basic|timer|queue|user_mode>` 切换示例，默认纯 M 选 [basic.c](../../examples/single/basic.c)，开启 `WCH_USER_MODE` 时选 [user_mode.c](../../examples/single/user_mode.c)），避免在正常代码里叠加 `#if`。

选芯片时使用 `-DWCH_TARGET=完整小写料号`，每个料号和配置各用一个目录。调试版仍保留符号，8 KiB RAM 及以下同时启用 `-Os`。
