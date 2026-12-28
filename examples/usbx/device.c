/**
 * SPDX-License-Identifier: Apache-2.0
 * @file device.c
 * @brief 初始化每个端口独享的 USBX 设备栈，并跟踪配置的生效与撤销。
 */
#include "../example.h"
#include "config.h"
#include "device.h"
#include "descriptors.h"
#include "ux_device_stack.h"
#include "ux_system.h"
#ifdef WCH_USBX_FS
#include "ux_dcd_wch_usbfs.h"
#else
#include "ux_dcd_wch.h"
#endif

static _Alignas(16) UCHAR memory[POOL_SIZE];
static volatile UINT active;
static volatile ULONG generation;
#ifdef WCH_USBX_H417
static TX_SEMAPHORE connected;
#endif

/** @brief 上拉前先准备接收通知、内存池、设备框架和类驱动，避免遗漏首个 SETUP。 */
void usb_echo_start(void)
{
#ifdef WCH_USBX_H417
    example_check(tx_semaphore_create(&connected, "USB ready", 0));
#endif
    example_check(ux_system_initialize(memory, sizeof(memory), UX_NULL, 0));
#ifdef WCH_USBX_FS
    UCHAR *hs = UX_NULL;
    ULONG hs_size = 0;
#else
    UCHAR *hs = high_speed;
    ULONG hs_size = sizeof(high_speed);
#endif
    example_check(ux_device_stack_initialize(hs, hs_size, full_speed, sizeof(full_speed), strings,
                                             sizeof(strings) - 1, languages, sizeof(languages),
                                             UX_NULL));
    usb_echo_register();
#ifdef WCH_USBX_FS
    example_check(wch_usbfs_start());
#else
#ifdef WCH_USBX_H417
    /* P2 与调试口共用 PB8/PB9，切换前保留 5 秒调试接入窗口。 */
    example_check(tx_thread_sleep(5u * TX_TIMER_TICKS_PER_SECOND));
    example_check(wch_usbhs_set_rx_gap(40));
#endif
    example_check(wch_usbhs_start());
#endif
}

void usb_echo_activate(void)
{
    active = 1;
#ifdef WCH_USBX_H417
    /* 只需保留一次唤醒，接收线程醒来后仍会重新确认 active。 */
    (void)tx_semaphore_ceiling_put(&connected, 1);
#endif
}

UINT usb_echo_deactivate(void)
{
    if (!active)
        return 0;
    active = 0;
    ++generation;
    return 1;
}

ULONG usb_echo_wait_ready(void)
{
    while (!active)
    {
#ifdef WCH_USBX_H417
        example_check(tx_semaphore_get(&connected, TX_WAIT_FOREVER));
#else
        /* V317 保留原有的线程等待方式，不增加常驻信号量。 */
        tx_thread_sleep(1);
#endif
    }
    return generation;
}

UINT usb_echo_is_current(ULONG session)
{
    return active && generation == session;
}
