/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs_common.h
 * @brief CH32H417、CH32X315、CH32V317 和 CH585M 共用的 USBHS 端点操作。
 * @details 突发和双缓冲驱动各自定义控制器状态位、包长来源及寄存器更新顺序。
 */
#ifndef WCH_USBHS_COMMON_H
#define WCH_USBHS_COMMON_H

#ifdef WCH_USBHS_RX_GAP
static UINT rx_gap_us;

UINT wch_usbhs_set_rx_gap(UINT us)
{
    if (us == 1u || us > 65536u)
        return UX_INVALID_PARAMETER;
    /* 由接收线程在两次提交之间设置。中断只读本次请求保存的间隔。 */
    rx_gap_us = us;
    return UX_SUCCESS;
}
#endif

/** @brief 在关中断的提交路径记录本次请求的计时参数，交给所选 DMA 引擎。 */
static inline void begin_transfer(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    slot->active = request;
#ifdef WCH_USBHS_BURST
    slot->bad_length = 0;
#endif
#ifdef WCH_USBHS_RX_GAP
    slot->gap_us = slot == &endpoints[1] && !slot->in ? rx_gap_us : 0;
#endif
    arm_packet(slot, request);
}

/* USBHS 收发应答使用独立寄存器。 */
#define response_bits(slot, state) (state)
#define HS_FRAME_NUMBER() (USBHSD->FRAME_NO & FRAME_MASK)

static inline void ep0_tx(uint8_t state)
{
    USBHSD->UEP0_TX_CTRL = state;
}

static inline void ep0_rx(uint8_t state)
{
    USBHSD->UEP0_RX_CTRL = state;
}

/** @brief 在发布 ACK 前保证 EP0 数据和发送长度均已写入。 */
static inline void ep0_send(UINT length, uint8_t toggle)
{
    USBHSD->UEP0_TX_LEN = length;
    dma_fence();
    ep0_tx(toggle | ACK);
}

#include "../dcd_transfer.h"
#include "../dcd_control.h"

/** @brief 安装 USBX 命令入口并按所选 IP 的复位位启动设备。 */
static inline UINT start_usbhs(uint8_t reset_bits)
{
    UINT status = register_dcd("USBHS", "USB control");
    if (status != UX_SUCCESS)
        return status;
    wch_usbhs_clock_init();
#ifdef WCH_USBHS_RX_GAP
    wch_hs_gap_init();
#endif
    USBHSD->CONTROL = reset_bits;
    /* 保持复位至少 10 µs，等待时让出 CPU，不重设 ThreadX 的节拍时钟。 */
    tx_thread_sleep(2);
    connect_device();
    return UX_SUCCESS;
}

#endif
