<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief LevelX NOR 掉电恢复验证示例说明。 -->

# LevelX NOR 掉电恢复（`LevelX/NOR/PowerLossRecovery`）

## 示例功能

用 `lx_ex_nor_sim_arm_power_loss()` 在逻辑扇区 0 从 V1 覆写为 V2 的三个位置中断写入。保留 RAM 模拟的介质内容，跳过正常关闭，重置控制块并调用 `lx_nor_flash_open_extended()`。逐一检查重开后读出的扇区版本和完整内容。

- **场景 A（写数据体中途断电）**：重开后检测到 `mapping_invalidated == 1`，自动作废半分配槽位，**完整回滚到 V1**；
- **场景 B（写新映射提交位前断电）**：重开后检测到 `mapping_write_interrupted == 1`，作废未提交映射，**完整回滚到 V1**；
- **场景 C（提交位刚清零、旧项尚未标废时断电）**：重开后检测到 `sector_obsoleted == 1`，补全旧项作废，**自动前滚到 V2**。

## 主要 API

- `lx_ex_nor_sim_arm_power_loss()` / `lx_ex_nor_sim_restore_power()`
- `lx_nor_flash_open_extended()`
- `lx_nor_flash_sector_write()` / `lx_nor_flash_sector_read()`

## 依赖组件

- ThreadX、LevelX（NOR）

## 硬件要求

无需外部 NOR 芯片（软件模拟后端），已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/lx-nor-pwr --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=LevelX/NOR/PowerLossRecovery
cmake --build build/examples/lx-nor-pwr
```

## 预期结果

- 日志依次打印场景 A（恢复 V1）、场景 B（恢复 V1）、场景 C（前滚 V2）及对应的 LevelX 内部诊断计数，最终输出 `PASS: NOR PowerLossRecovery (3 cut points) verified`。

## 注意事项

- 这三个模拟中断点仅验证特定映射状态下的恢复行为。真实 Flash 编程或擦除过程中突然断电、多个扇区组成的文件更新均需另行验证。
