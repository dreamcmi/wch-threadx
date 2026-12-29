/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usb_gap_tmr.c
 * @brief CH585M 和 CH592F 的 USBFS、CH585M 的 USBHS 用 TMR2 检测 EP1 OUT 整包后的空闲间隔。
 */
/* 旧版 MRS 工程可能编译整个 soc/single 目录，其他目标不应依赖 USBX 头文件。 */
#if defined(WCH_USBX_CH585) || defined(WCH_USBX_CH592)
#include "wch_device.h"
#include WCH_CHIP_HEADER
#ifdef WCH_USBX_FS
#include "wch_usbfs.h"
#else
#include "wch_usbhs.h"
#endif

enum
{
    COUNTS_PER_US = WCH_TIMER_HZ / 1000000u,
#ifdef WCH_USBX_CH592
    FS_FIRST_GAP_US = 120u,
    FS_GAP_US = 200u
#else
    FS_GAP_US = 155u
#endif
};

_Static_assert(WCH_TIM != 2 && TMR2_IRQn == 25, "USBX requires TMR2");
_Static_assert(WCH_TIMER_HZ == FREQ_SYS && WCH_TIMER_HZ % 1000000u == 0,
               "TMR2 requires integer counts per us");
_Static_assert(COUNTS_PER_US * 65536u < (1u << 26), "TMR2 count overflow");

/** @brief 关中断时先停止并清零计数，再写一清除周期标志，避免旧事件交付下一次请求。 */
static inline void gap_stop(void)
{
    R8_TMR2_CTRL_MOD = RB_TMR_ALL_CLEAR;
    R8_TMR2_INT_FLAG = RB_TMR_IF_CYC_END;
}

/** @brief 在 USB 上拉前初始化。USB 事务与计时同时挂起时，先处理优先级为 0 的 USB。 */
static void gap_init(void)
{
    PFIC_DisableIRQ(TMR2_IRQn);
    R8_TMR2_INTER_EN = 0;
    R8_TMR2_CTRL_DMA = 0;
    gap_stop();
    PFIC_ClearPendingIRQ(TMR2_IRQn);
    PFIC_SetPriority(TMR2_IRQn, 0x80);
    R8_TMR2_INTER_EN = RB_TMR_IE_CYC_END;
    PFIC_EnableIRQ(TMR2_IRQn);
}

/** @brief 在关中断的提交路径用系统时钟重装 TMR2。@param us 间隔，单位 µs。 */
static inline void gap_start(unsigned us)
{
    gap_stop();
    if (us >= 2u && us <= 65536u)
    {
        R32_TMR2_CNT_END = us * COUNTS_PER_US;
        R8_TMR2_CTRL_MOD = RB_TMR_COUNT_EN;
    }
}

/** @brief 只在有效的周期中断中停表，忽略停表或重装前挂起的中断。 */
static inline UINT gap_elapsed(void)
{
    if (!(R8_TMR2_INT_FLAG & RB_TMR_IF_CYC_END))
        return 0;
    gap_stop();
    return 1;
}

#ifdef WCH_USBX_FS
void wch_usbfs_gap_init(void)
{
    gap_init();
}

void wch_usbfs_gap_stop(void)
{
    gap_stop();
}

void wch_usbfs_gap_restart(void)
{
#ifdef WCH_USBX_CH592
    /* 每次交付或取消都停表。首次启动缩短单包等待，连续整包重装时给下一包留出余量。 */
    gap_start((R8_TMR2_CTRL_MOD & RB_TMR_COUNT_EN) ? FS_GAP_US : FS_FIRST_GAP_US);
#else
    gap_start(FS_GAP_US);
#endif
}

UINT wch_usbfs_gap_elapsed(void)
{
    return gap_elapsed();
}
#else
void wch_hs_gap_init(void)
{
    gap_init();
}

void wch_hs_gap_stop(void)
{
    gap_stop();
}

void wch_hs_gap_start(unsigned us)
{
    gap_start(us);
}

void wch_hs_gap_isr(void)
{
    if (gap_elapsed())
        wch_hs_gap_elapsed();
}
#endif
#endif
