/**
 * SPDX-License-Identifier: Apache-2.0
 * @file user_memory.c
 * @brief H417 用户态的中断权限和静态 PMP 区域。只在本核第一次调度前配置。
 */
#include "platform.h"

#ifdef WCH_PMP
extern uint8_t __wch_user_code_start[], __wch_user_code_end[];
extern uint8_t __wch_user_data_start[], __wch_user_data_end[];
#ifdef Core_V3F
extern uint8_t __wch_vectors_start[], __wch_vectors_end[];
#endif

/** @brief 将链接脚本保证对齐的二次幂区间编码为 NAPOT。 */
static uintptr_t napot(const uint8_t *start, const uint8_t *end)
{
    return ((uintptr_t)start >> 2) | ((((uintptr_t)end - (uintptr_t)start) >> 3) - 1u);
}

/** @brief 按编号优先匹配 U 代码 RX、U 数据 RW、向量表和兜底拒绝区。 */
static void setup_pmp(void)
{
    const uint32_t code = napot(__wch_user_code_start, __wch_user_code_end);
    const uint32_t data = napot(__wch_user_data_start, __wch_user_data_end);
    const uint32_t all = 0x1FFFFFFFu; /* NAPOT 覆盖从零起的整个 4 GiB。 */
#ifdef Core_V3F
    /* V3F 从 U 态响应 TIM 时对向量表做取指检查。只开放 1 KiB 地址表的 X 权限。 */
    const uint32_t vectors = napot(__wch_vectors_start, __wch_vectors_end);
    const uint32_t policy = 0x181C1B1Du;
#else
    const uint32_t vectors = 0;
    const uint32_t policy = 0x18001B1Du;
#endif
    __asm__ volatile("csrw pmpcfg0, zero\n"
                     "csrw pmpaddr0, %0\n"
                     "csrw pmpaddr1, %1\n"
                     "csrw pmpaddr2, %2\n"
                     "csrw pmpaddr3, %3\n"
                     "csrw pmpcfg0, %4\n"
                     "fence iorw, iorw\nfence.i"
                     :
                     : "r"(code), "r"(data), "r"(vectors), "r"(all), "r"(policy)
                     : "memory");
    uint32_t a, b, c, d, config;
    __asm__ volatile("csrr %0, pmpaddr0\ncsrr %1, pmpaddr1\n"
                     "csrr %2, pmpaddr2\ncsrr %3, pmpaddr3\ncsrr %4, pmpcfg0"
                     : "=r"(a), "=r"(b), "=r"(c), "=r"(d), "=r"(config));
    if (a != code || b != data || c != vectors || d != all || config != policy)
        wch_panic_detail(WCH_FAULT_PMP, config);
}
#endif

/** @brief 关闭 U 态修改 MIE、MPIE 的映射，锁住软件压栈配置。读回不一致就停止启动。 */
void wch_user_setup(void)
{
    uint32_t control, stack;
    __asm__ volatile("csrc 0xbc0, %0\ncsrw 0x804, %1" : : "r"(1u << 5), "r"(1u << 31) : "memory");
    __asm__ volatile("csrr %0, 0xbc0\ncsrr %1, 0x804" : "=r"(control), "=r"(stack));
    if ((control & (1u << 5)) || stack != (1u << 31))
        wch_panic_detail(WCH_FAULT_USER_CSR, stack);
#ifdef WCH_PMP
    setup_pmp();
#endif
}
