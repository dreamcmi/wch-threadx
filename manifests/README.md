<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 第三方依赖版本锁定清单与升级核对步骤。 -->

# 依赖清单（`manifests/`）

- [targets.json](targets.json) 按完整型号登记目标，可以直接写配置对象或引用 `profiles`。H4 共用 `boards/ch32h417qeu6/`。`series`、`soc`、`sdk`、`port` 和 `gcc` 分别选择系列、芯片、依赖、端口和工具链主版本。`flash` 以 KiB 为单位。默认板由 `default` 指定。
- [versions.cmake](versions.cmake) 锁定每个 EVT 的版本、官网文件地址、SHA-256、目录和解压范围。ThreadX 共用一组 `TX_*`，同时记录标签和完整提交号。

例如 `ch32h417qeu6` 的 `sdk` 是 `H417`，对应 `WCH_H417_*`。当前使用 `CH32H417EVT-1.81` 和 `v6.5.2.202603b_rel`。多个板可共用一个包。每个键只写一条 `set(KEY "值")`，不在这里拼路径或展开 CMake 变量。以分号分隔的 `INCLUDE` 是包内文件名前缀，`ROOT` 是解压后相对版本目录的例程路径。

[CMake](../cmake/dependencies.cmake) 和 [Python](../tools/target.py) 读取相同清单。运行 `python tools/fetch.py --list-targets` 可以查看板型与实际版本，不会下载。

## 升级 EVT 或 ThreadX 版本

1. 核实新版本包的官方来源，算好压缩包 SHA-256（ThreadX 同时核对 zip 注释里的 Git 提交号），更新 `versions.cmake`。
2. 运行 `python tools/fetch.py --target ch32h417qeu6` 校验缓存并按需解压到 `third_party/`。其他板换成相应的目录名。发现本地改过的原厂文件时会停止。
3. 换空目录构建，核对启动汇编、链接脚本、向量表和官方回归用例清单。升级后产生的新基线另存，保留旧版的测试依据。
