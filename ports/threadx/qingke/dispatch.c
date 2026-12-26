/**
 * SPDX-License-Identifier: Apache-2.0
 * @file dispatch.c
 * @brief 以 ThreadX 的就绪指针为准，统一管理首次调度、主动切换和中断抢占。
 */
#include "tx_api.h"
#include "tx_thread.h"
#include "tx_initialize.h"
#include "tx_timer.h"
#include "frame.h"
#include "wch_fault.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

_Static_assert(sizeof(wch_frame) == WCH_FRAME_SIZE, "frame size");
_Static_assert((WCH_FRAME_SIZE | WCH_CALL_SIZE) % 16 == 0, "stack alignment");
#ifndef __riscv_flen
_Static_assert(WCH_CALL_S0 + WCH_SAVED_S_COUNT * sizeof(uint32_t) <= WCH_CALL_SIZE,
               "saved integer registers");
#else
_Static_assert(offsetof(wch_frame, fcsr) == WCH_FCSR, "fcsr offset");
_Static_assert(offsetof(wch_frame, f) == WCH_FP, "f0 offset");
#endif
_Static_assert(offsetof(wch_frame, isr) == WCH_ISR, "isr offset");
_Static_assert(offsetof(wch_frame, call_frame) == WCH_CALL_FRAME, "frame type offset");
_Static_assert(offsetof(wch_frame, x[0]) == WCH_EPC, "mepc offset");
_Static_assert(offsetof(wch_frame, x[5]) == WCH_T0, "t0 offset");
_Static_assert(offsetof(wch_frame, x[2]) == WCH_STATUS, "mstatus offset");

#ifndef WCH_IRQ_STACK_BYTES
#define WCH_IRQ_STACK_BYTES 4096
#endif
#ifndef WCH_IDLE_STACK_BYTES
#define WCH_IDLE_STACK_BYTES 1024
#endif
_Static_assert((WCH_IRQ_STACK_BYTES | WCH_IDLE_STACK_BYTES) % 16 == 0, "stack alignment");
_Static_assert(WCH_IDLE_STACK_BYTES >= WCH_FRAME_SIZE + 16, "idle stack too small");
static _Alignas(16) uint32_t irq_stack[WCH_IRQ_STACK_BYTES / 4];
static _Alignas(16) uint32_t idle_stack[WCH_IDLE_STACK_BYTES / 4];
static wch_frame *idle_frame;
extern void wch_tick_init(void);
#ifdef WCH_USER_MODE
extern void wch_user_setup(void);
#endif
/** @brief 本核链接脚本划出的应用内存首地址，已隔离 EVT 的 C 库堆。 */
extern UCHAR __tx_free_memory_start[];

#if defined(TX_ENABLE_EVENT_TRACE) && defined(WCH_TRACE_BYTES)
#include "tx_trace.h"

/* 各核独立链接，保留固定符号，调试器可直接导出整个缓冲区。 */
_Alignas(4) UCHAR wch_trace_buffer[WCH_TRACE_BYTES];
_Static_assert(sizeof(wch_trace_buffer) >= sizeof(TX_TRACE_HEADER) +
                                               WCH_TRACE_OBJECTS * sizeof(TX_TRACE_OBJECT_ENTRY) +
                                               2 * sizeof(TX_TRACE_BUFFER_ENTRY),
               "TraceX buffer too small");

/** @brief 仅在本核初始化态调用。由 ThreadX 注册已有对象并维护环形写指针。 */
void wch_trace_init(void)
{
    UINT status = tx_trace_enable(wch_trace_buffer, sizeof(wch_trace_buffer), WCH_TRACE_OBJECTS);
    if (status != TX_SUCCESS)
        wch_panic_detail(WCH_FAULT_APP_API, status);
}
#endif

#if defined(TX_ENABLE_EXECUTION_CHANGE_NOTIFY) || defined(TX_EXECUTION_PROFILE_ENABLE)
#define WCH_EXECUTION_NOTIFY
/** @brief 与上游执行通知接口一致，开启时由应用或执行分析组件实现。 */
extern VOID _tx_execution_thread_enter(VOID);
extern VOID _tx_execution_thread_exit(VOID);
extern VOID _tx_execution_isr_enter(VOID);
extern VOID _tx_execution_isr_exit(VOID);
#endif

/** @brief 没有就绪线程时等待外部中断，空闲帧与中断栈相互独立。 */
static void idle(void)
{
    for (;;)
    {
#ifdef TX_NO_WFI
        __asm__ volatile("nop" ::: "memory");
#else
        __asm__ volatile("wfi" ::: "memory");
#endif
    }
}

/** @brief 为首次执行构造与抢占恢复完全相同的机器态帧。 */
static wch_frame *initial_frame(uintptr_t end, void (*entry)(void))
{
    wch_frame *f = (wch_frame *)((end & ~(uintptr_t)15) - WCH_FRAME_SIZE);
    memset(f, 0, sizeof(*f));
    f->x[0] = (uintptr_t)entry;
    f->x[2] = WCH_INITIAL_STATUS;
    __asm__ volatile("mv %0, gp" : "=r"(f->x[3]));
    __asm__ volatile("mv %0, tp" : "=r"(f->x[4]));
    return f;
}

/** @brief ThreadX 传入栈末字节地址，先转为开区间上界再对齐。 */
void _tx_thread_stack_build(TX_THREAD *thread, void (*entry)(void))
{
    thread->tx_thread_stack_ptr = initial_frame((uintptr_t)thread->tx_thread_stack_end + 1, entry);
}

/** @brief 初始化系统栈、应用首块可用内存和时基。 */
void _tx_initialize_low_level(void)
{
    __asm__ volatile("csrci mstatus, 8" ::: "memory");
    memset(irq_stack, 0xA5, sizeof(irq_stack));
    _tx_thread_system_stack_ptr = irq_stack + WCH_IRQ_STACK_BYTES / 4;
    _tx_initialize_unused_memory = __tx_free_memory_start;
    idle_frame = initial_frame((uintptr_t)(idle_stack + WCH_IDLE_STACK_BYTES / 4), idle);
#ifdef WCH_USER_MODE
    wch_user_setup();
#endif
    wch_tick_init();
}

/** @brief 中断关闭时提交本核上下文。首次调度的 previous 为空。 */
static wch_frame *select_thread(wch_frame *previous)
{
    TX_THREAD *current = _tx_thread_current_ptr;
    TX_THREAD *next = _tx_thread_execute_ptr;
    if (current)
    {
        current->tx_thread_stack_ptr = previous;
        if (_tx_timer_time_slice)
            current->tx_thread_time_slice = _tx_timer_time_slice;
    }
    else if (previous)
    {
        idle_frame = previous;
    }
    _tx_thread_current_ptr = next;
    _tx_timer_time_slice = next ? next->tx_thread_time_slice : 0;
    if (!next)
        return idle_frame;
    next->tx_thread_run_count++;
#ifdef WCH_EXECUTION_NOTIFY
    _tx_execution_thread_enter();
#endif
    return next->tx_thread_stack_ptr;
}

/** @brief 首次调度及主动交出处理器。中断抢占由 ISR 退出路径发送执行通知。 */
wch_frame *wch_dispatch(wch_frame *previous)
{
#ifdef WCH_EXECUTION_NOTIFY
    if (previous)
        _tx_execution_thread_exit();
#endif
    return select_thread(previous);
}

/** @brief 记录中断层数，仅在最外层且允许抢占时选择下一个线程。 */
wch_frame *wch_irq_dispatch(wch_frame *frame, void (*isr)(void))
{
    /* 回调和执行通知可能检查线程栈，必须在二者之前发布真正的被打断现场。 */
    if (++_tx_thread_system_state == 1 && _tx_thread_current_ptr)
        _tx_thread_current_ptr->tx_thread_stack_ptr = frame;
#ifdef TX_ENABLE_EVENT_TRACE
    /* 在 ISR 状态内配对记录，空闲时 current 可能为空。回调前保存本次中断号。 */
    ULONG irq;
    __asm__ volatile("csrr %0, mcause" : "=r"(irq));
    irq &= 0x7FFFFFFFUL;
    tx_trace_isr_enter_insert(irq);
#endif
#ifdef WCH_EXECUTION_NOTIFY
    _tx_execution_isr_enter();
#endif
    isr();
    __asm__ volatile("csrci mstatus, 8" ::: "memory");
#ifdef WCH_EXECUTION_NOTIFY
    _tx_execution_isr_exit();
#endif
#ifdef TX_ENABLE_EVENT_TRACE
    tx_trace_isr_exit_insert(irq);
#endif
    --_tx_thread_system_state;
    if (irq_stack[0] != 0xA5A5A5A5u)
        wch_panic_detail(WCH_FAULT_IRQ_STACK, irq_stack[0]);
    /* 只有中断直接返回同一线程才跳过重新调度。主动交出后即使重选原线程，
       也要按官方调度入口配对执行通知并递增运行次数。 */
    if (_tx_thread_system_state || _tx_thread_preempt_disable ||
        _tx_thread_current_ptr == _tx_thread_execute_ptr)
        return frame;
    return select_thread(frame);
}
