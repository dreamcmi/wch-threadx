/**
 * SPDX-License-Identifier: Apache-2.0
 * @file user_mode.c
 * @brief 单核混合态的特权 CSR 加固入口，由端口 _tx_initialize_low_level() 在开节拍前调用。
 */
#include "platform.h"
#include "user_mode.h"
#include "wch_device.h"

enum
{
    GINTENR_GATE_NONE = 0,
    GINTENR_GATE_CLEAR = 1, /* 青稞 V3 新代：0xBC0 bit5 = 0 关闭 U 态 0x800 映射 */
    GINTENR_GATE_SET = 2    /* 青稞 V4：0xBC0 bit5 = 1 关闭 U 态 0x800 映射 */
};

/** @brief 校验青稞核级特权控制位，关闭 U 态中断映射并锁定硬件压栈配置，随后配置 PMP。 */
void wch_user_setup(void)
{
    uint32_t control = 0;
    uint32_t stack = 0;
    if (WCH_CORE_GINTENR_GATE == GINTENR_GATE_CLEAR)
    {
        __asm__ volatile("csrc 0xbc0, %0" : : "r"(1u << 5) : "memory");
        __asm__ volatile("csrr %0, 0xbc0" : "=r"(control));
        if (control & (1u << 5))
            wch_panic_detail(WCH_FAULT_USER_CSR, control);
    }
    else if (WCH_CORE_GINTENR_GATE == GINTENR_GATE_SET)
    {
        __asm__ volatile("csrs 0xbc0, %0" : : "r"(1u << 5) : "memory");
        __asm__ volatile("csrr %0, 0xbc0" : "=r"(control));
        if (!(control & (1u << 5)))
            wch_panic_detail(WCH_FAULT_USER_CSR, control);
    }
    const uint32_t expected_stack = WCH_CORE_HAS_INTSYSCR_LOCK ? (1u << 31) : 0u;
    __asm__ volatile("csrw 0x804, %0" : : "r"(expected_stack) : "memory");
    __asm__ volatile("csrr %0, 0x804" : "=r"(stack));
    if (stack != expected_stack)
        wch_panic_detail(WCH_FAULT_USER_CSR, stack);
    wch_pmp_setup();
}
