/**
 * SPDX-License-Identifier: Apache-2.0
 * @file boot.c
 * @brief 单核 M 态入口。默认不占用串口、LED 或调试引脚。
 */
#include "tx_api.h"
#include "firmware_versions.h"
#include "../image_id.h"
#include "platform.h"
#include <errno.h>
#include <stddef.h>

#define WCH_STRING_INNER(x) #x
#define WCH_STRING(x) WCH_STRING_INNER(x)

/** @brief 固件自带数据，复制 BIN 后仍可确认具体型号和依赖。 */
const char wch_firmware[] = WCH_EVT_VERSION " ThreadX-" TX_RELEASE " " WCH_STRING(WCH_BOARD_ID);
volatile uint32_t wch_fault;
volatile uint32_t wch_fault_mepc;
volatile uint32_t wch_fault_mcause;
volatile uint32_t wch_fault_caller;
volatile uint32_t wch_fault_detail;

/** @brief 限制 newlib 堆的边界。默认预留为零，绝不借用 ThreadX 内存和启动栈。
 *  @param increment 堆顶移动的字节数，允许回退。只在线程或初始化阶段调用。
 *  @return 成功返回原堆顶，超出预留区时返回 (void *)-1。
 *  @details 只保护堆顶本身。应用若要多线程使用 malloc，还要提供所用 C 库的分配器锁。
 */
void *__wrap__sbrk(ptrdiff_t increment)
{
    extern char _end[], _heap_end[];
    static uintptr_t top;
    uintptr_t status;
    __asm__ volatile("csrrci %0, mstatus, 8" : "=r"(status) : : "memory");
    const uintptr_t start = (uintptr_t)_end;
    const uintptr_t limit = (uintptr_t)_heap_end;
    const uintptr_t old = top ? top : start;
    /* 无符号减法避免对最小负数直接取反。先比较余量，再移动堆顶。 */
    const int fits = increment < 0 ? 0u - (uintptr_t)increment <= old - start
                                   : (uintptr_t)increment <= limit - old;
    if (fits)
        top = old + (uintptr_t)increment;
    if (status & 8u)
        __asm__ volatile("csrsi mstatus, 8" : : : "memory");
    if (!fits)
    {
        errno = ENOMEM;
        return (void *)-1;
    }
    return (void *)old;
}

/** @brief 默认停机钩子不做任何外设操作，产品代码可定义同名强符号接管复位或保护动作。 */
__attribute__((weak)) void wch_panic_hook(unsigned code, uint32_t detail)
{
    (void)code;
    (void)detail;
}

/** @brief 公共停机路径：关中断、保存调用方地址与附加值，仅在硬件异常时抓取 mepc/mcause。 */
static _Noreturn void panic_halt(unsigned code, uint32_t detail, uintptr_t caller)
{
    __asm__ volatile("csrci mstatus, 8" ::: "memory");
    wch_fault_caller = (uint32_t)caller;
    wch_fault_detail = detail;
    if (code == WCH_FAULT_HARDFAULT)
    {
        __asm__ volatile("csrr %0, mepc" : "=r"(wch_fault_mepc));
        __asm__ volatile("csrr %0, mcause" : "=r"(wch_fault_mcause));
    }
    wch_fault = code;
    wch_panic_hook(code, detail);
    for (;;)
        __asm__ volatile("nop");
}

/** @brief 报告初始化失败、栈溢出或意外的内核退出。 */
_Noreturn void wch_panic(unsigned code)
{
    panic_halt(code, 0u, (uintptr_t)__builtin_return_address(0));
}

/** @brief 报告带状态码的故障，同时保留精确调用方 PC 供调试器反查。 */
_Noreturn void wch_panic_detail(unsigned code, uint32_t detail)
{
    panic_halt(code, detail, (uintptr_t)__builtin_return_address(0));
}

/** @brief 原厂启动已完成数据搬运和 BSS 清零。直至首次线程恢复都保持 MIE 关闭。 */
int main(void)
{
    __asm__ volatile("csrci mstatus, 8" ::: "memory");
    wch_clock_init();
    tx_kernel_enter();
    wch_panic(WCH_FAULT_KERNEL_EXIT);
}
