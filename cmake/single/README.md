<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核构建入口和镜像选择。 -->

# 单核构建

[target.cmake](target.cmake) 检查 `WCH_TIM`、整数模式和不支持的选项，调用 [prepare.py](../../tools/single/prepare.py) 生成启动文件与链接脚本，登记增量构建需要跟踪的原厂文件。

[images.cmake](images.cmake) 使用 `single_evt` 编译启动汇编和时钟代码。`single` 只选一个应用入口，默认使用[计数器](../../examples/single/README.md)。本地启用 API 回归、官方用例时，分别走独立的测试入口。

选芯片时使用 `-DWCH_TARGET=完整小写料号`，每个料号和配置各用一个目录。调试版仍保留符号，8 KiB RAM 及以下同时启用 `-Os`。
