/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_random.c
 * @brief CH32H417 网络栈的硬件随机数源，采用 CH32H417EVT-1.81 轮询方式。
 */
#include "netx_random.h"
#include "platform.h"
#include "debug.h"
#include "ch32h417_rcc.h"
#include "ch32h417_rng.h"
#include "tx_api.h"

/* 启动阶段还没有系统节拍，运行期也不能假定调用者已经开中断。 */
#define RNG_POLL_LIMIT 1000000u

/** @brief 同时检查当前和锁存的时钟、种子错误，故障时保留 SR 供调试器读取。
 *  @return 未报错时的 RNG 状态。NX_RAND 没有错误返回通道，不能返回占位值。
 */
static uint32_t rng_status(void)
{
    uint32_t status = RNG->SR;
    if (status & (RNG_SR_CECS | RNG_SR_SECS | RNG_SR_CEIS | RNG_SR_SEIS))
        wch_panic_detail(WCH_FAULT_RNG, status);
    return status;
}

#ifdef Core_V3F
void wch_netx_random_init(void)
{
    /* 与原厂 RNG 示例相同，沿用系统初始化后的时钟源。调用方在唤醒 V5F 前执行屏障。 */
    RCC_HBPeriphClockCmd(RCC_HBPeriph_RNG, ENABLE);
    RNG_Cmd(ENABLE);
    for (unsigned i = 0; i < RNG_POLL_LIMIT; ++i)
        if (rng_status() & RNG_SR_DRDY)
            return;
    wch_panic_detail(WCH_FAULT_RNG, 0);
}
#endif

#if defined(Core_V5F) || Run_Core == Run_Core_V3F
uint32_t wch_netx_random(void)
{
    TX_INTERRUPT_SAVE_AREA
    for (unsigned i = 0; i < RNG_POLL_LIMIT; ++i)
    {
        if (!(rng_status() & RNG_SR_DRDY))
            continue;

        /* AMP 仅 V5F 读 DR。同核其他线程可能已取走该字，故屏蔽中断后复查就绪位。
           不在临界区等待硬件，读取并复查错误位后恢复调用者原来的中断状态。 */
        TX_DISABLE
        if (rng_status() & RNG_SR_DRDY)
        {
            uint32_t value = RNG_GetRandomNumber();
            (void)rng_status();
            TX_RESTORE
            return value;
        }
        TX_RESTORE
    }
    wch_panic_detail(WCH_FAULT_RNG, 0);
}
#endif
