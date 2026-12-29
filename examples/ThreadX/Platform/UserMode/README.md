<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief WCH 青稞 M/U 混合态与 PMP 示例说明。 -->

# WCH 青稞 M/U 混合态与 PMP（`ThreadX/Platform/UserMode`）

## 示例功能

演示本仓库青稞 RV32I 端口的机器态（M 态）与用户态（U 态）混合特权级运行及硬件 PMP 隔离机制：

1. 在 M 态创建静态消息队列 `u_report` 与只读授权表 `g_user_grants`，仅向 U 态线程授予 `HANDLE_SEND_REPORT`（`WCH_U_QUEUE_SEND`）权限。
2. 通过 `wch_user_thread_create()` 创建双栈 U 态线程 `u_work`（代码段 `WCH_USER_CODE`、数据/栈段 `WCH_USER_DATA`）。
3. U 态线程首先尝试调用未授权句柄验证 M 态安全拦截（预期返回 `TX_CALLER_ERROR`），随后每 200 ms 经由 `wch_u_sleep()`、`wch_u_time_get()`、`wch_u_queue_send()` 通过 `ecall` 向 M 态上报序号与时间戳。
4. M 态监控线程 `m_mon` 接收消息、检查 `wch_user_fault` 无异常，并输出日志与更新 `example_count`。

## 主要 API

- `wch_user_thread_create()`
- `WCH_USER_CODE` / `WCH_USER_DATA` / `wch_user_grant` / `wch_user_config`
- `wch_u_sleep()` / `wch_u_time_get()` / `wch_u_queue_send()`
- `wch_user_fault`

## 依赖组件

- ThreadX
- WCH 青稞 RV32I 用户态端口（[ports/threadx/qingke/i/wch_user.h](../../../../ports/threadx/qingke/i/wch_user.h)）

## 必要配置宏

- `WCH_USER_MODE=ON`（必需）
- `WCH_PMP=ON`（支持硬件 PMP 的芯片建议开启，无 PMP 的 V4B/V3B 芯片设为 `OFF`）

## 硬件要求

支持具备 U 态特权级的青稞 RV32I 单核（如 CH32V307、CH32V208、CH32V203 等）与双核目标（CH32H417）。硬件仅有 M 态的 V2A/V2C/V3A 及 RV32E 芯片在配置阶段会被拒绝。详细兼容表见[青稞 M/U 用户态与 PMP 指南](../../../../docs/user-mode.md)。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC（含硬件 PMP，使用内置预设）
cmake --preset single-user
cmake --build --preset single-user

# 双核 CH32H417QEU6（含硬件 PMP，使用内置预设）
cmake --preset dual-user
cmake --build --preset dual-user

# 无 PMP 的单核目标（如 CH32V203）
cmake -G Ninja -B build/examples/tx-umode-v203 --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v203c8t6 -DWCH_USER_MODE=ON -DWCH_PMP=OFF -DWCH_EXAMPLE=ThreadX/Platform/UserMode
cmake --build build/examples/tx-umode-v203
```

## 预期运行结果

- 每 200 ms 收到一条来自 U 态线程的 ECALL 队列消息，`faults=0`：
  `[00000200][I][TX_UMODE] seq=1 u_tick=200 faults=0 pmp=ON`
- 单核无串口目标上可观察 `example_count` 每 200 ms 递增 1。

## 注意事项

- U 态线程的 `TX_THREAD` 控制块、内核栈（`>= 2048 B`）、`wch_user_config`、授权表及队列对象必须位于 M 态内存区；用户栈（`>= 128 B`，16 字节对齐）须加 `WCH_USER_DATA`。
- U 态代码（`WCH_USER_CODE`）中禁止直接调用普通 `tx_*`、串口函数或 M 区辅助函数（包括隐式 64 位除法库函数），否则开启 PMP 后会触发取指/访存异常并终止该 U 线程。
