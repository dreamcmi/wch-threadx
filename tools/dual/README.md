<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief H417 镜像校验、MRS3 和下载工具。 -->

# H4 双核工具

H4 的 `wch_image_id` 记录料号、运行核、`Run_Core` 与固件用途。五份镜像均用独立的 `wch_h4_timers` 记录 V3F 和 V5F 的时基编号，每核占一个字节，255 表示 SysTick。组包前，工具将这两个字节与 CMake 解析得到的 `WCH_H4_TIMERS` 和实际编译宏逐一核对。

V3F 负责两核的 TIM 时钟和中断路由，切换时基后要在构建目录运行 `cmake --build .` 完整重建。只更新 V5F 会因旧引导或旧 AMP 固件而报错。

旧归档缺少双核时基记录时，`check.py --check-only` 可复核已有 ELF、BIN 和组合文件，无法确认跨核时基。重新组包、预览、烧录或导出工程前，请先重新配置并完整构建。复核没有身份字段的 H417QEU6 旧 `basic`、`timer` 和 `queue` 示例时，V3F 检查 `amp_init`，V5F 检查串口初始化的归属。其他封装不套用官方板的串口约定。

平时使用[上一级的命令](../README.md)。这里处理 H415、H416 和 H417 的镜像及工程。备用 RAM 下载仅适用于已验证的 CH32H417QEU6 官方板。

| 文件 | 做什么 |
| --- | --- |
| [__init__.py](__init__.py) | 标记系列模块，导入时不操作设备 |
| [layout.py](layout.py) | 定义两核的地址范围、时钟、TIM 中断、运行模式和烧录文件 |
| [image.py](image.py) | 核对五份 ELF 的入口、向量、内存、PMP 和镜像身份，区分同一核的单核运行与 AMP 镜像，检查引导程序没有链接内核 |
| [mrs.py](mrs.py) | 选择 EVT 中的双核模板，导出 V3Only、V5Only、AMP 三套工程 |
| [flash.py](flash.py) | 使用双核 OpenOCD 配置，写入、完整校验和复位运行各用独立连接，详见[烧录预览与校验](../README.md#烧录预览与校验) |
| [evt_flash.py](evt_flash.py)、[evt_load.c](evt_load.c) | 在 PC 上编译备用下载程序，由 V3F 在 RAM 中执行 Flash 写入 |

## 备用 RAM 下载的工作原理

只有单独运行 [备用命令](../evt_flash.py) 才使用这条通路。普通下载出错不会自动换用它。

1. `evt_flash.py` 用当前工程的 WCH GCC 把 `evt_load.c` 和锁定版本的 `ch32h417_flash.c` 编译成一个不带启动库的裸机小程序（入口 `_start`，装在 V3F 的 RAM `0x20100000`）。
2. OpenOCD 停核后，把下载程序传到 `0x20100000` 并先校验一遍，再把待烧录的镜像（上限 128 KiB，按 256 字节补 `0xFF`）传到 `0x20120000`，同时往状态区 `0x20118000` 写入长度、整包 CRC32 和启动口令 `0x417FC001`。
3. V3F 从 `0x20100000` 开始执行 `run()`：先核对芯片 ID（`0x4170051D`）、选项字保护位（`FLASH->OBR` / `FLASH->WPR`）、长度和整包 CRC32，全部合格才调用原厂 `FLASH_ROM_ERASE` / `FLASH_ROM_WRITE` 写入程序区，写完逐字回读比对，把状态码置为 `6` 后原地停住。
4. `evt_flash.py` 保持停核并检查状态码和 CRC32。通过后，另起连接用 `verify_image` 校验完整镜像，成功后再连接、核对芯片 ID 并复位运行。整个过程不改写引导区、保护位或选项字。
