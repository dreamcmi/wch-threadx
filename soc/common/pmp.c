/**
 * SPDX-License-Identifier: Apache-2.0
 * @file pmp.c
 * @brief 青稞单核的 4 区域静态 NAPOT PMP 配置。
 * @details U 态 Flash 代码区为 RX，SRAM 数据区为 RW，向量表可选 X，其余访问拒绝。
 */
#include "platform.h"
#include "user_mode.h"
#include "wch_device.h"

_Static_assert(WCH_CORE_PMP_REGIONS >= 4, "Single-core PMP requires at least 4 hardware regions");

extern uint8_t __wch_user_code_start[], __wch_user_code_end[];
extern uint8_t __wch_user_data_start[], __wch_user_data_end[];
extern uint8_t __wch_vectors_start[], __wch_vectors_end[];

/** @brief 将链接脚本保证二次幂大小与自然对齐的闭开区间编码为 RISC-V NAPOT 地址。 */
static uint32_t napot(const uint8_t *start, const uint8_t *end)
{
    return ((uint32_t)(uintptr_t)start >> 2) |
           ((((uint32_t)(uintptr_t)end - (uint32_t)(uintptr_t)start) >> 3) - 1u);
}

/** @brief 按槽位编号优先顺序配置静态 PMP，读回任意寄存器不一致即停机报 0xE3。 */
void wch_pmp_setup(void)
{
    const uint32_t code = napot(__wch_user_code_start, __wch_user_code_end);
    const uint32_t data = napot(__wch_user_data_start, __wch_user_data_end);
    const uint32_t vectors =
        WCH_CORE_PMP_VECTOR_X ? napot(__wch_vectors_start, __wch_vectors_end) : 0u;
    const uint32_t all = 0x1FFFFFFFu; /* NAPOT 覆盖 0x00000000..0xFFFFFFFF 全部 4 GiB。 */
    const uint32_t policy = WCH_CORE_PMP_VECTOR_X ? 0x181C1B1Du : 0x18001B1Du;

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
