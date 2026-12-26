<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 构建入口和各系列的分工。 -->

# 构建文件怎么找

[根目录入口](../CMakeLists.txt) 负责按顺序加载下面的文件。

| 文件 | 做什么 |
| --- | --- |
| [target.cmake](target.cmake) | 在启用工具链前确认板型，拒绝复用其他板的缓存，生成 `wch-target.json` |
| [wch.cmake](wch.cmake) | 根据清单的主版本找 WCH GCC、objcopy 和 size |
| [dependencies.cmake](dependencies.cmake) | 选取原厂包和各层源码路径，生成 `firmware_versions.h`，核对 GCC 版本 |
| [ports/](ports/README.md) | 按系列配置给出的 ABI 选择上下文实现，给出内核需要的汇编文件 |
| [threadx.cmake](threadx.cmake) | 构建公共 ThreadX 库，登记镜像与内核库，按引导、具体示例或测试类型设置 `WCH_IMAGE_ROLE`，供[板级入口](../boards/image_id.h)标记固件用途 |
| [dual/](dual/README.md) | 处理双核 H4 的时基、启动、链接脚本、引导和 AMP |
| [single/](single/README.md) | 从单核清单取料号参数，检查选项，准备原厂文件副本并构建单一镜像 |

默认查找 MounRiver Studio 3 自带的工具链。H417 使用 GCC 12，其他安装位置可设置 `WCH_GCC_BIN`，指向包含 `riscv-wch-elf-gcc.exe` 的目录。

板型清单的 `series` 决定从 `single/` 还是 `dual/` 加载各层代码。`dual-release`、`dual-debug` 和 `dual-user` 默认选择 CH32H417QEU6，`h417-*` 兼容预设继承同一配置，构建目录沿用各自的预设名。

普通示例只用仓库里的 `CMakePresets.json`。本地有测试套件时，CMake 再加载 `tests/cmake/` 下的公共选项和对应系列的选项，测试预设放在 `CMakeUserPresets.json`。新板需要提供哪些文件见[新增目标](../docs/add-target.md)。
