/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbd_pma.c
 * @brief CH32V20x 独立 USBD 控制端点与全速等时双缓冲。
 * @details CH32FV2x_V3xRM V2.5 第 21 章。USBD 与 CAN 共享 512 B 专用分组存储器。
 */
#ifdef WCH_USBX_USBD
#include "wch_usbfs.h"
#include "ux_device_stack.h"
#include "ux_system.h"
#include "ux_utility.h"
#include "ch32v20x.h"
#include <string.h>

#if !defined(WCH_USBX_ISO) || defined(UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT)
#error "USBD requires single-direction ISO endpoints"
#endif

/* §21.3 表 21-5～7。通用寄存器和 PMA 均按半字访问，两个有效半字之间空出两字节。 */
#define USBD_REG(offset) (*(volatile uint16_t *)(0x40005c00u + (offset)))
#define EPR(n) USBD_REG(4u * (n))
#define CNTR USBD_REG(0x40u)
#define ISTR USBD_REG(0x44u)
#define DADDR USBD_REG(0x4cu)
#define BTABLE USBD_REG(0x50u)
#define PMA(offset) (*(volatile uint16_t *)(0x40006000u + 2u * (offset)))
#define BANK_ADDR(n, bank) PMA(8u * (n) + 4u * (bank))
#define BANK_COUNT(n, bank) PMA(8u * (n) + 4u * (bank) + 2u)

enum
{
    ENDPOINTS = 4,
    CTR_RX = 0x8000,
    DTOG_RX = 0x4000,
    STAT_RX = 0x3000,
    SETUP_RX = 0x0800,
    TYPE_ISO = 0x0400,
    TYPE_CONTROL = 0x0200,
    STATUS_OUT = 0x0100,
    CTR_TX = 0x0080,
    DTOG_TX = 0x0040,
    STAT_TX = 0x0030,
    EP_ADDRESS = 0x000f,
    EP_RW = TYPE_ISO | TYPE_CONTROL | STATUS_OUT | EP_ADDRESS,
    EP_TOGGLE = DTOG_RX | STAT_RX | DTOG_TX | STAT_TX,
    EP_FLAGS = CTR_RX | CTR_TX,
    ACK = 0x30,
    NAK = 0x20,
    STALL = 0x10,
    TOGGLE = DTOG_TX,
    INT_CTR = 0x8000,
    INT_OVERRUN = 0x4000,
    INT_ERROR = 0x2000,
    INT_WAKE = 0x1000,
    INT_SUSPEND = 0x0800,
    INT_RESET = 0x0400,
    INT_MASK = INT_CTR | INT_RESET | INT_SUSPEND | INT_WAKE,
    FORCE_SUSPEND = 8,
    FORCE_RESET = 1,
    DEVICE_ENABLE = 0x80,
    COUNT_MASK = 0x03ff,
    MAX_PACKET = 64,
    /* §21.2.2 接收区预留 CRC。66 B 按 32 B 块向上取整，NUM_BLOCK 写块数减一。 */
    RX_SIZE = 96,
    RX_COUNT = 0x8000 | ((RX_SIZE / 32 - 1) << 10),
    CONTROL_TX = ENDPOINTS * 8,
    CONTROL_RX = CONTROL_TX + MAX_PACKET,
    ISO_TX = CONTROL_RX + RX_SIZE,
    ISO_RX = ISO_TX + 2 * MAX_PACKET
};
_Static_assert(ISO_RX + 2 * RX_SIZE == 512, "USBD PMA layout must fit 512 bytes");

typedef struct
{
    UX_SLAVE_ENDPOINT *endpoint;
    UX_SLAVE_TRANSFER *active;
    uint16_t packet_size;
    uint8_t in;
    uint8_t iso;
    uint8_t bank;
} WCH_ENDPOINT;

static WCH_ENDPOINT endpoints[ENDPOINTS];
#include "../dcd_state.h"
_Static_assert((UINT)CONTROL_SIZE == MAX_PACKET, "USBD EP0 uses 64-byte packets");

/** @brief 写 EPR 的普通位和翻转位。CTR 写 0 才清除，另一个方向即使刚完成也不能丢。 */
static inline void ep_update(UINT n, UINT mask, UINT value, UINT clear)
{
    UINT old = EPR(n);
    EPR(n) = (((old & ~mask) | (value & mask)) & EP_RW) | ((old ^ value) & mask & EP_TOGGLE) |
             (EP_FLAGS & ~clear);
}

/** @brief 按 PMA 的逻辑字节地址写入。奇数包的末尾只访问一个源字节。 */
static void pma_write(UINT address, const UCHAR *data, UINT size)
{
    for (UINT i = 0; i < size; i += 2)
    {
        UINT word = data[i];
        if (i + 1 < size)
            word |= data[i + 1] << 8;
        PMA(address + i) = word;
    }
}

/** @brief 从 PMA 读出实际收到的字节，不改动短包后的应用缓冲。 */
static void pma_read(UINT address, UCHAR *data, UINT size)
{
    for (UINT i = 0; i < size; i += 2)
    {
        UINT word = PMA(address + i);
        data[i] = word;
        if (i + 1 < size)
            data[i + 1] = word >> 8;
    }
}

static inline UINT high_speed_active(void)
{
    return 0;
}

static inline UINT bus_reset_pending(void)
{
    return ISTR & INT_RESET;
}

static inline UINT bus_suspended(void)
{
    return !!(CNTR & FORCE_SUSPEND);
}

/** @brief 提交时端点已暂停。IN 的另一个缓冲保持空包，OUT 只在等待请求时开放。 */
static inline void iso_begin(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    UINT n = slot - endpoints;
    slot->active = request;
    slot->bank = !!(EPR(n) & (slot->in ? DTOG_TX : DTOG_RX));
    if (slot->in)
    {
        UINT size = request ? request->ux_slave_transfer_request_requested_length : 0;
        if (size)
            pma_write(BANK_ADDR(n, slot->bank), request->ux_slave_transfer_request_data_pointer,
                      size);
        BANK_COUNT(n, slot->bank) = size;
        BANK_COUNT(n, !slot->bank) = 0;
    }
    else
    {
        if (!request)
            return;
        /* ERR 是全局粘滞标志，上一请求和控制端点留下的错误不计入本次接收。 */
        ISTR = (uint16_t)~(INT_ERROR | INT_OVERRUN);
    }
    /* 先发布载荷和长度，再把端点从 DISABLED 切换为 VALID。 */
    dma_fence();
    ep_update(n, STAT_TX | STAT_RX, slot->in ? STAT_TX : STAT_RX, EP_FLAGS);
}

/** @brief 停止一个方向并结算已完成的包。返回时不再持有应用缓冲。
 *  @return 本次事务的 USBX 完成码。取消或超时只保留实际长度，不唤醒调用方。
 */
static UINT iso_stop(WCH_ENDPOINT *slot)
{
    UINT n = slot - endpoints;
    ep_update(n, STAT_RX | STAT_TX, 0, 0);
    dma_fence();
    UINT status = EPR(n);
    UINT flags = ISTR;
    ep_update(n, 0, 0, EP_FLAGS);
    UX_SLAVE_TRANSFER *request = slot->active;
    if (!request || !(status & (slot->in ? CTR_TX : CTR_RX)))
        return UX_TRANSFER_NOT_READY;
    request->ux_slave_transfer_request_actual_length = 0;
    if (flags & INT_RESET)
        return UX_TRANSFER_BUS_RESET;
    /* 表 21-3。硬件已切到下一块，刚完成的缓冲与 DTOG 相反。若已绕回，
     * 说明至少错过了一次完成事件，不能把后来的包交给本次请求。 */
    UINT bank = !(status & (slot->in ? DTOG_TX : DTOG_RX));
    if (bank != slot->bank)
        return UX_TRANSFER_ERROR;
    UINT size = BANK_COUNT(n, bank) & COUNT_MASK;
    if (size > request->ux_slave_transfer_request_requested_length ||
        (!slot->in && (flags & INT_OVERRUN)))
        return UX_TRANSFER_BUFFER_OVERFLOW;
    if (!slot->in)
    {
        /* 等时 OUT 即使 CRC 错也置 CTR_RX。ERR 无端点编号，保守丢弃这次接收。 */
        if (flags & INT_ERROR)
            return UX_TRANSFER_ERROR;
        pma_read(BANK_ADDR(n, bank), request->ux_slave_transfer_request_data_pointer, size);
    }
    request->ux_slave_transfer_request_actual_length = size;
    return UX_SUCCESS;
}

static UINT iso_pause(WCH_ENDPOINT *slot)
{
    (void)iso_stop(slot);
    return !bus_reset_pending();
}

static inline void disable_endpoint(WCH_ENDPOINT *slot)
{
    if (!resetting)
        (void)iso_pause(slot);
}

/** @brief 四项描述表覆盖 EP0～3。仅有一对收发缓冲，同一方向不能重复分配。 */
static UINT create_endpoint(UX_SLAVE_ENDPOINT *ep)
{
    const UX_ENDPOINT_DESCRIPTOR *desc = &ep->ux_slave_endpoint_descriptor;
    UINT n = desc->bEndpointAddress & 0x7f;
    UINT in = desc->bEndpointAddress & DIRECTION;
    UINT type = desc->bmAttributes & UX_MASK_ENDPOINT_TYPE;
    if (n >= ENDPOINTS || endpoints[n].endpoint)
        return UX_FUNCTION_NOT_SUPPORTED;
    if (n)
    {
        if (type != UX_ISOCHRONOUS_ENDPOINT || !iso_descriptor_valid(ep, MAX_PACKET))
            return UX_FUNCTION_NOT_SUPPORTED;
        for (UINT i = 1; i < ENDPOINTS; ++i)
            if (endpoints[i].endpoint && endpoints[i].in == in)
                return UX_FUNCTION_NOT_SUPPORTED;
    }
    else if (type != UX_CONTROL_ENDPOINT || desc->wMaxPacketSize != CONTROL_SIZE)
        return UX_FUNCTION_NOT_SUPPORTED;

    WCH_ENDPOINT *slot = &endpoints[n];
    slot->endpoint = ep;
    slot->in = in;
    slot->packet_size = desc->wMaxPacketSize;
    slot->iso = n != 0;
    ep->ux_slave_endpoint_ed = slot;
    if (!n)
        return UX_SUCCESS;

    TX_INTERRUPT_SAVE_AREA
    TX_DISABLE
    if (!resetting && !bus_reset_pending())
    {
        /* §21.3.6 等时端点固定双缓冲，EP_KIND 只用于批量和控制端点。 */
        ep_update(n, EP_RW | EP_TOGGLE, TYPE_ISO | n, EP_FLAGS);
        for (UINT bank = 0; bank < 2; ++bank)
        {
            BANK_ADDR(n, bank) = in ? ISO_TX + bank * MAX_PACKET : ISO_RX + bank * RX_SIZE;
            BANK_COUNT(n, bank) = in ? 0 : RX_COUNT;
        }
        iso_begin(slot, UX_NULL);
    }
    TX_RESTORE
    return UX_SUCCESS;
}

static inline UINT control_response_valid(ULONG setup)
{
    return !resetting && setup == setup_count && !bus_reset_pending() && !(EPR(0) & CTR_RX);
}

static inline void ep0_tx(uint8_t state)
{
    ep_update(0, STAT_TX, state, 0);
}

static inline void ep0_rx(uint8_t state)
{
    ep_update(0, STAT_RX, state << 8, 0);
}

static inline UINT ep0_rx_length(void)
{
    return BANK_COUNT(0, 1) & COUNT_MASK;
}

static inline void ep0_next_out(void)
{
    ep0_rx(ACK);
}

static inline void ep0_send(UINT length, uint8_t toggle)
{
    /* USBD 收到 SETUP 后自动置两个方向为 DATA1，后续成功事务由硬件翻转。 */
    (void)toggle;
    pma_write(CONTROL_TX, ep0, length);
    BANK_COUNT(0, 0) = length;
    dma_fence();
    if (!(EPR(0) & CTR_RX))
        ep0_tx(ACK);
}

#include "../dcd_transfer.h"
#include "../dcd_control.h"

/** @brief 在强制复位或总线复位期间配置 EP0，数据端点等 USBX 选择接口后再启用。 */
static void reset_device(void)
{
    BTABLE = 0;
    for (UINT n = 1; n < ENDPOINTS; ++n)
        ep_update(n, EP_RW | EP_TOGGLE, n, EP_FLAGS);
    BANK_ADDR(0, 0) = CONTROL_TX;
    BANK_COUNT(0, 0) = 0;
    BANK_ADDR(0, 1) = CONTROL_RX;
    BANK_COUNT(0, 1) = RX_COUNT;
    ep_update(0, EP_RW | EP_TOGGLE, TYPE_CONTROL | STAT_RX | NAK, EP_FLAGS);
    DADDR = DEVICE_ENABLE;
    control.ready = control.received = control.remaining = control.zlp = control.address = 0;
}

/** @brief SETUP 优先于旧 IN。先取完 PMA 数据再清 CTR_RX，避免下一次 SETUP 覆盖。 */
static void control_done(void)
{
    UINT status = EPR(0);
    if (status & CTR_RX)
    {
        UINT size = ep0_rx_length();
        if (status & SETUP_RX)
        {
            ++setup_count;
            control.ready = control.received = control.address = 0;
            if (size == sizeof(control.setup))
                pma_read(CONTROL_RX, control.setup, size);
            ep_update(0, STATUS_OUT | STAT_TX | STAT_RX, NAK | (NAK << 8), EP_FLAGS);
            if (size == sizeof(control.setup))
                setup_data_stage();
            else
                ep_update(0, STAT_TX | STAT_RX, STALL | (STALL << 8), 0);
        }
        else if (status & STATUS_OUT)
            ep_update(0, STATUS_OUT | STAT_RX, (size ? STALL : ACK) << 8, CTR_RX);
        else
        {
            if (size <= sizeof(ep0))
                pma_read(CONTROL_RX, ep0, size);
            control_out();
            ep_update(0, 0, 0, CTR_RX);
        }
    }
    else if (status & CTR_TX)
    {
        ep_update(0, 0, 0, CTR_TX);
        if (control.remaining || control.zlp)
            control_in(0);
        else if (control.setup[0] & DIRECTION)
            ep_update(0, STATUS_OUT | STAT_RX, STATUS_OUT | STAT_RX, 0);
        else
        {
            /* SET_ADDRESS 只在控制写的 IN 状态包传输完成后生效。 */
            if (control.address)
            {
                DADDR = control.address;
                control.address = 0;
            }
            ep0_rx(ACK);
        }
    }
}

/** @brief 空闲 IN 的双缓冲长度均为零，完成时只需清中断。 */
static void iso_done(UINT n)
{
    WCH_ENDPOINT *slot = &endpoints[n];
    UX_SLAVE_TRANSFER *request = slot->active;
    if (!slot->endpoint || !request || resetting || !(EPR(n) & (slot->in ? CTR_TX : CTR_RX)))
    {
        ep_update(n, 0, 0, EP_FLAGS);
        return;
    }
    UINT result = iso_stop(slot);
    if (bus_reset_pending())
        return;
    iso_begin(slot, UX_NULL);
    request->ux_slave_transfer_request_completion_code = result;
    request->ux_slave_transfer_request_status =
        result == UX_SUCCESS ? UX_TRANSFER_STATUS_COMPLETED : UX_TRANSFER_STATUS_ABORT;
    tx_semaphore_put(&request->ux_slave_transfer_request_semaphore);
}

void wch_usbfs_isr(void)
{
    UINT flags = ISTR;
    if (flags & INT_RESET)
    {
        resetting = BUS_RESET;
        ++bus_resets;
        reset_device();
        CNTR = INT_MASK;
        ISTR = 0;
        tx_event_flags_set(&events, RESET_EVENT, TX_OR);
    }
    else if (flags & INT_CTR)
    {
        /* 高低两路共用 ISTR，硬件优先报告等时端点。其余 CTR 保留到下一次进入。 */
        UINT n = flags & EP_ADDRESS;
        if (!n)
            control_done();
        else if (n < ENDPOINTS)
            iso_done(n);
    }
    else if (flags & (INT_WAKE | INT_SUSPEND))
    {
        CNTR = (flags & INT_WAKE) ? INT_MASK : INT_MASK | FORCE_SUSPEND;
        ISTR = (uint16_t)~(flags & (INT_WAKE | INT_SUSPEND));
        tx_event_flags_set(&events, POWER_EVENT, TX_OR);
    }
}

/** @brief 按 §21.2.2 顺序在 FRES 期间配置描述表和默认地址，最后开放两路中断。 */
static void connect_device(void)
{
    reset_device();
    /* LOCKUP_RSTF 写 1 清除，启用上拉时保留复位现场。 */
    EXTEN->EXTEN_CTR = (EXTEN->EXTEN_CTR & ~EXTEN_LOCKUP_RSTF) | EXTEN_USBD_PU_EN;
    CNTR = 0;
    ISTR = 0;
    resetting = 0;
    NVIC_ClearPendingIRQ(USB_HP_CAN1_TX_IRQn);
    NVIC_ClearPendingIRQ(USB_LP_CAN1_RX0_IRQn);
    CNTR = INT_MASK;
    NVIC_EnableIRQ(USB_HP_CAN1_TX_IRQn);
    NVIC_EnableIRQ(USB_LP_CAN1_RX0_IRQn);
}

UINT wch_usbfs_start(void)
{
    UINT status = register_dcd("USBD", "USB control");
    if (status != UX_SUCCESS)
        return status;
    wch_usbfs_clock_init();
    CNTR = FORCE_RESET;
    tx_thread_sleep(2);
    connect_device();
    return UX_SUCCESS;
}
#endif
