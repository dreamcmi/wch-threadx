<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 内核组件全部 72 个独立示例总索引与构建指南。 -->

# ThreadX 内核示例总览（共 72 个）

本目录按 12 个专题组织 **72 个独立示例**，涵盖 ThreadX 内核机制与 WCH 青稞平台特性。各示例使用统一的 `UINT example_init(void)` 入口。

## 实板验证范围

在 [2026-12-29 的 H417 功能短测](../README.md#实板验证范围)中，72 个示例均至少一次达到预期，修复后集中复测了其中 7 项。常规示例使用 CH32H417QEU6 的 V3F 核，软中断由 PFIC IRQ 14 触发。两个平台示例的配置不同。

- [UserMode](Platform/UserMode/README.md) 使用 `dual-user` 的 `v3f.bin`，开启 M/U 和 PMP，检查 U 态线程持续上报且无用户故障。本次未注入越权访问。
- [DualCoreAMP](Platform/DualCoreAMP/README.md) 使用纯 M 态 `amp_pair.bin`，检查双核节拍和共享区握手进度。调试器须让 V3F 和 V5F 同时运行。

[StackCheckOverflow](Thread/StackCheckOverflow/README.md) 通过受控修改栈哨兵验证通知回调。[TickOverflow](Timer/TickOverflow/README.md) 用 `tx_time_set()` 将逻辑时钟移到回绕点附近，未等待实际运行数十天。[SystemTick](Timer/SystemTick/README.md) 核对正常节拍与计时器进度，未强制制造回绕瞬间中断挂起的情况。

## 公共模块与构建方式

- [common/tx_example_common.h](common/tx_example_common.h)：按芯片 RAM 自动适配线程栈大小、统一教学优先级常量、线程状态名称映射与栈水位扫描函数 `tx_example_stack_high_water()`。
- 示例的外设要求和内存需求需分别核对。小容量目标先查链接结果，确认各线程栈、控制块、中断栈和日志区能放入 RAM，再按实际负载检查栈水位。H417 的短测结果仅适用于该板配置。
- 以下命令以 `ThreadX/Timer/Periodic` 为例。切换示例时请核对目标板资源和示例所需选项。

```powershell
# 单核目标（CH32V307RC）
cmake -G Ninja -B build/examples/tx-demo --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Timer/Periodic
cmake --build build/examples/tx-demo

# 双核目标（CH32H417QEU6）
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Timer/Periodic
cmake --build --preset dual-release
```

部分历史短名称兼容映射：`basic` → `ThreadX/Thread/SingleThread`、`timer` → `ThreadX/Timer/NotifyThread`、`queue` → `ThreadX/Queue/ProducerConsumer`、`user_mode` → `ThreadX/Platform/UserMode`、`amp` → `ThreadX/Platform/DualCoreAMP`。

---

## 1. Thread 线程管理（9 个）

| 示例路径 | 说明 |
| --- | --- |
| [ThreadX/Thread/SingleThread](Thread/SingleThread/README.md) | 单线程静态创建、周期休眠与心跳输出 |
| [ThreadX/Thread/MultiThread](Thread/MultiThread/README.md) | 采样、处理与监控三线程协同运行 |
| [ThreadX/Thread/EntryInput](Thread/EntryInput/README.md) | 多线程复用同一入口并通过 `thread_input` 传入实例参数 |
| [ThreadX/Thread/SuspendResume](Thread/SuspendResume/README.md) | 延迟启动（`TX_DONT_START`）、`tx_thread_suspend()` 与 `tx_thread_resume()` |
| [ThreadX/Thread/SleepRelinquish](Thread/SleepRelinquish/README.md) | 对比 `tx_thread_relinquish()` 同优先级让出与 `tx_thread_sleep()` 定时休眠 |
| [ThreadX/Thread/TerminateResetDelete](Thread/TerminateResetDelete/README.md) | 线程创建、运行、终止、重置重启与安全删除全生命周期 |
| [ThreadX/Thread/InfoGet](Thread/InfoGet/README.md) | `tx_thread_identify()` 与 `tx_thread_info_get()` 遍历查询线程状态 |
| [ThreadX/Thread/EntryExitNotify](Thread/EntryExitNotify/README.md) | `tx_thread_entry_exit_notify()` 监听线程进入与退出事件 |
| [ThreadX/Thread/StackCheckOverflow](Thread/StackCheckOverflow/README.md) | `TX_ENABLE_STACK_CHECKING` 栈水位监测与栈错误通知回调 |

## 2. Scheduler 调度机制（7 个）

| 示例路径 | 说明 |
| --- | --- |
| [ThreadX/Scheduler/PriorityScheduling](Scheduler/PriorityScheduling/README.md) | 基于优先级的严格最高优先级先行调度 |
| [ThreadX/Scheduler/PreemptiveScheduling](Scheduler/PreemptiveScheduling/README.md) | 高优先级就绪立即抢占正在执行的低优先级线程 |
| [ThreadX/Scheduler/TimeSlicing](Scheduler/TimeSlicing/README.md) | 同优先级线程非零 `time_slice` 时间片轮转调度 |
| [ThreadX/Scheduler/DynamicPriority](Scheduler/DynamicPriority/README.md) | `tx_thread_priority_change()` 运行期动态提升与恢复优先级 |
| [ThreadX/Scheduler/PreemptionThreshold](Scheduler/PreemptionThreshold/README.md) | ThreadX 独有抢占阈值（`preempt_threshold` / `tx_thread_preemption_change()`） |
| [ThreadX/Scheduler/PriorityInversion](Scheduler/PriorityInversion/README.md) | 互斥锁关闭继承（`TX_NO_INHERIT`）复现经典优先级反转现象 |
| [ThreadX/Scheduler/PriorityInheritance](Scheduler/PriorityInheritance/README.md) | 互斥锁开启优先级继承（`TX_INHERIT`）消除优先级反转 |

## 3. Semaphore 信号量（6 个）

| 示例路径 | 说明 |
| --- | --- |
| [ThreadX/Semaphore/Binary](Semaphore/Binary/README.md) | 使用 `tx_semaphore_ceiling_put(..., 1)` 实现二值信号量 |
| [ThreadX/Semaphore/Counting](Semaphore/Counting/README.md) | 计数信号量累计突发事件并逐个消费 |
| [ThreadX/Semaphore/BlockingNonBlocking](Semaphore/BlockingNonBlocking/README.md) | 对比 `TX_NO_WAIT` 非阻塞轮询与 `TX_WAIT_FOREVER` 阻塞等待 |
| [ThreadX/Semaphore/Timeout](Semaphore/Timeout/README.md) | 有限超时等待（`TX_NO_INSTANCE`）与超时恢复处理 |
| [ThreadX/Semaphore/ResourcePool](Semaphore/ResourcePool/README.md) | 计数信号量管理多实例并发资源槽位池 |
| [ThreadX/Semaphore/IsrSync](Semaphore/IsrSync/README.md) | 真实 PFIC 软中断调用 `tx_semaphore_put()` 同步唤醒线程 |

## 4. Mutex 互斥量（6 个）

| 示例路径 | 说明 |
| --- | --- |
| [ThreadX/Mutex/Basic](Mutex/Basic/README.md) | `tx_mutex_create()` / `tx_mutex_get()` / `tx_mutex_put()` 串行化互斥访问 |
| [ThreadX/Mutex/Recursive](Mutex/Recursive/README.md) | 同一持有线程递归嵌套获取与对称释放互斥量 |
| [ThreadX/Mutex/Timeout](Mutex/Timeout/README.md) | 有限超时等待返回 `TX_NOT_AVAILABLE` 及失败回退策略 |
| [ThreadX/Mutex/PriorityInheritance](Mutex/PriorityInheritance/README.md) | 互斥量优先级继承运行期动态提升验证 |
| [ThreadX/Mutex/SharedResource](Mutex/SharedResource/README.md) | 保护多字段共享复合数据结构防止并发撕裂 |
| [ThreadX/Mutex/DeadlockAvoidance](Mutex/DeadlockAvoidance/README.md) | 演示交叉加锁死锁风险及固定加锁序/超时退避规避方案 |

## 5. Queue 消息队列（11 个）

| 示例路径 | 说明 |
| --- | --- |
| [ThreadX/Queue/Basic](Queue/Basic/README.md) | 静态消息队列创建、基础收发与容量查询 |
| [ThreadX/Queue/BlockingNonBlocking](Queue/BlockingNonBlocking/README.md) | 对比 `TX_WAIT_FOREVER` 与 `TX_NO_WAIT` 队列收发行为 |
| [ThreadX/Queue/Timeout](Queue/Timeout/README.md) | 队列发送与接收超时（`TX_QUEUE_FULL` / `TX_QUEUE_EMPTY`）及恢复 |
| [ThreadX/Queue/FullEmptyHandling](Queue/FullEmptyHandling/README.md) | 满/空边界处理与 `tx_queue_front_send()` 紧急消息插队 |
| [ThreadX/Queue/Flush](Queue/Flush/README.md) | `tx_queue_flush()` 清空积压消息并唤醒挂起发送者 |
| [ThreadX/Queue/StructTransfer](Queue/StructTransfer/README.md) | 按值拷贝传递对齐结构体消息（含 `_Static_assert` 布局检查） |
| [ThreadX/Queue/PointerTransfer](Queue/PointerTransfer/README.md) | 双队列（空闲队列 + 工作队列）传递缓冲区指针并管理所有权 |
| [ThreadX/Queue/ZeroCopy](Queue/ZeroCopy/README.md) | `TX_BLOCK_POOL` 配合队列实现零拷贝大数据帧传递 |
| [ThreadX/Queue/ProducerConsumer](Queue/ProducerConsumer/README.md) | 经典单生产者-单消费者异步解耦模型 |
| [ThreadX/Queue/MultiProducerConsumer](Queue/MultiProducerConsumer/README.md) | 多生产者-多消费者（MPMC）并发队列收发与来源统计 |
| [ThreadX/Queue/ReceiveNotify](Queue/ReceiveNotify/README.md) | `tx_queue_send_notify()` 回调配合事件标志复用监听多条队列 |

## 6. EventFlags 事件标志组（7 个）

| 示例路径 | 说明 |
| --- | --- |
| [ThreadX/EventFlags/SingleFlag](EventFlags/SingleFlag/README.md) | 单一事件标志位设置与等待 |
| [ThreadX/EventFlags/MultiFlagOr](EventFlags/MultiFlagOr/README.md) | 多事件位 `TX_OR` 监听，任一条件就绪即触发 |
| [ThreadX/EventFlags/MultiFlagAnd](EventFlags/MultiFlagAnd/README.md) | 多事件位 `TX_AND` 组合等待，全部依赖就绪才汇总执行 |
| [ThreadX/EventFlags/AutoClear](EventFlags/AutoClear/README.md) | 对比 `TX_OR` / `TX_OR_CLEAR` 与 `TX_AND` / `TX_AND_CLEAR` 清除语义 |
| [ThreadX/EventFlags/Timeout](EventFlags/Timeout/README.md) | 事件等待超时返回 `TX_NO_EVENTS` 及交替恢复处理 |
| [ThreadX/EventFlags/IsrNotify](EventFlags/IsrNotify/README.md) | 真实 PFIC 软中断调用 `tx_event_flags_set()` 唤醒线程 |
| [ThreadX/EventFlags/MultiThreadSync](EventFlags/MultiThreadSync/README.md) | 多线程汇合屏障与双阶段广播同步 |

## 7. BytePool 字节内存池（4 个）

| 示例路径 | 说明 |
| --- | --- |
| [ThreadX/BytePool/Basic](BytePool/Basic/README.md) | 静态字节内存池创建、变长分配、校验、状态查询与释放 |
| [ThreadX/BytePool/WaitTimeout](BytePool/WaitTimeout/README.md) | 内存不足时有限超时返回 `TX_NO_MEMORY` 及释放后自动唤醒 |
| [ThreadX/BytePool/Fragmentation](BytePool/Fragmentation/README.md) | 演示交错释放导致的外部碎片与全释放后惰性合并恢复 |
| [ThreadX/BytePool/Exhaustion](BytePool/Exhaustion/README.md) | 字节池耗尽检测与安全降级释放策略 |

## 8. BlockPool 块内存池（3 个）

| 示例路径 | 说明 |
| --- | --- |
| [ThreadX/BlockPool/Basic](BlockPool/Basic/README.md) | 固定大小块的 O(1) 确定性分配、零外部碎片与信息查询 |
| [ThreadX/BlockPool/WaitTimeout](BlockPool/WaitTimeout/README.md) | 块池满载阻塞等待超时（`TX_NO_MEMORY`）与归还唤醒 |
| [ThreadX/BlockPool/WithQueue](BlockPool/WithQueue/README.md) | 定长块池与消息队列联合传递及入队失败防泄漏回滚 |

## 9. Timer 软件定时器与时间管理（8 个）

| 示例路径 | 说明 |
| --- | --- |
| [ThreadX/Timer/OneShot](Timer/OneShot/README.md) | 单次软件定时器（`reschedule_ticks = 0`）到期校验与重装激活 |
| [ThreadX/Timer/Periodic](Timer/Periodic/README.md) | 周期软件定时器（`reschedule_ticks > 0`）定时触发与周期校验 |
| [ThreadX/Timer/StartStop](Timer/StartStop/README.md) | `TX_NO_ACTIVATE` 创建、`tx_timer_activate()` 与 `tx_timer_deactivate()` 动态启停 |
| [ThreadX/Timer/ChangePeriod](Timer/ChangePeriod/README.md) | 运行期修改周期规范顺序：`deactivate -> tx_timer_change -> activate` |
| [ThreadX/Timer/NotifyThread](Timer/NotifyThread/README.md) | 定时器回调仅释放信号量，耗时业务延后至工作线程执行 |
| [ThreadX/Timer/SystemTick](Timer/SystemTick/README.md) | `tx_time_get()` 时间基准、毫秒换算与硬件高精度计数器校验 |
| [ThreadX/Timer/ElapsedTimeout](Timer/ElapsedTimeout/README.md) | 基于 Tick 的总预算耗时统计与递减剩余超时等待 |
| [ThreadX/Timer/TickOverflow](Timer/TickOverflow/README.md) | 32 位 Tick 溢出回绕安全无符号差值算法（结合 `tx_time_set()` 实时跨越 `0xFFFFFFFF`） |

## 10. Interrupt 中断与临界区（5 个）

| 示例路径 | 说明 |
| --- | --- |
| [ThreadX/Interrupt/IsrInteraction](Interrupt/IsrInteraction/README.md) | 真实 PFIC 软中断顶半部入队+置事件与高优先级底半部综合交互 |
| [ThreadX/Interrupt/IsrSemaphore](Interrupt/IsrSemaphore/README.md) | 中断中释放信号量（`tx_semaphore_put()`）立即抢占唤醒高优先级线程 |
| [ThreadX/Interrupt/IsrEventFlags](Interrupt/IsrEventFlags/README.md) | 中断中按硬件状态位图调用 `tx_event_flags_set()` 通知分发线程 |
| [ThreadX/Interrupt/IsrQueue](Interrupt/IsrQueue/README.md) | 中断中以 `TX_NO_WAIT` 突发投递结构化消息到队列并处理满队列 |
| [ThreadX/Interrupt/CriticalSection](Interrupt/CriticalSection/README.md) | `TX_INTERRUPT_SAVE_AREA` / `TX_DISABLE` / `TX_RESTORE` 保护共享结构与嵌套保存语义 |

## 11. Performance 性能与运行诊断（4 个）

| 示例路径 | 说明 |
| --- | --- |
| [ThreadX/Performance/RuntimeInfo](Performance/RuntimeInfo/README.md) | 运行期查询线程、队列、信号量与字节池元数据（`*_info_get()`） |
| [ThreadX/Performance/KernelStats](Performance/KernelStats/README.md) | 内核性能计数器查询（`tx_*_performance_info_get()` / `system_info_get()`） |
| [ThreadX/Performance/ContextSwitchBench](Performance/ContextSwitchBench/README.md) | 双线程乒乓上下文切换周期数与微秒耗时基准测试 |
| [ThreadX/Performance/StackUsage](Performance/StackUsage/README.md) | 多线程历史最高栈水位与使用率百分比实时监控 |

## 12. Platform WCH 平台特性（2 个）

| 示例路径 | 说明 |
| --- | --- |
| [ThreadX/Platform/UserMode](Platform/UserMode/README.md) | WCH 青稞 M/U 混合特权级与硬件 PMP 隔离（U 态经 ECALL 队列向 M 态上报） |
| [ThreadX/Platform/DualCoreAMP](Platform/DualCoreAMP/README.md) | CH32H417 双核 AMP IPC/HSEM 握手（同时支持纯 M 态与 M/U 混合态） |
