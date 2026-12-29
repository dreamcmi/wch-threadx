/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ux_dcd_wch_usbhs_double_buffer.c
 * @brief USBHS 双缓冲 DMA 设备控制器，适用于 CH32V317WCU6。
 * @details DATA0/1 选择两组 DMA 地址。INT_BUSY 保护事务状态，整包可走快速中断入口。
 */
#include "ux_dcd_wch.h"
#ifndef WCH_USBHS_DOUBLE_BUFFER
#error "This USBHS driver requires double-buffer DMA"
#endif
#include "ux_device_stack.h"
#include "ux_system.h"
#include "ux_utility.h"
#include "wch_fault.h"
#include "ch32v30x.h"
#include "ch32v30x_usb.h"
#include <string.h>

enum
{
    RESET_EVENT = 1,
    SETUP_EVENT = 2,
    POWER_EVENT = 4,
    BUS_RESET = 1,
    SIE_RECOVERY = 2,
    CONTROL_SIZE = 64,
    /* USBX 的数据端点预算不含 EP0。双缓冲模式下一个编号只分配给一个方向。 */
    ENDPOINTS = UX_MAX_DEVICE_ENDPOINTS + 1,
    DIRECTION = 0x80,
    FRAME_MASK = USBHS_SOF_FRAME_NUM,
    ACK = USBHS_UEP_T_RES_ACK,
    TOGGLE = USBHS_UEP_T_TOG_DATA1,
    AUTO_TOGGLE = USBHS_UEP_T_TOG_AUTO,
    NAK = USBHS_UEP_T_RES_NAK,
    STALL = USBHS_UEP_T_RES_STALL
};

_Static_assert(UX_MAX_DEVICE_ENDPOINTS > 0 && UX_MAX_DEVICE_ENDPOINTS <= USBHS_UIS_ENDP_MASK,
               "USBHS supports endpoint numbers 1 to 15");
_Static_assert(TOGGLE == USBHS_UEP_R_TOG_DATA1 && AUTO_TOGGLE == USBHS_UEP_R_TOG_AUTO &&
                   NAK == USBHS_UEP_R_RES_NAK && STALL == USBHS_UEP_R_RES_STALL,
               "USBHS IN/OUT control bits must match");

typedef struct
{
    UX_SLAVE_ENDPOINT *endpoint;
    UX_SLAVE_TRANSFER *active;
    volatile uint8_t *response;
    volatile uint32_t *dma[2];
    volatile uint16_t *length;
    uint16_t packet_size;
    uint16_t last;
    uint8_t toggle;
    uint8_t in;
    uint8_t paired;
#ifdef WCH_USBHS_RX_GAP
    UINT gap_us;
#endif
} WCH_ENDPOINT;

static WCH_ENDPOINT endpoints[ENDPOINTS];
#ifdef WCH_USBHS_RX_GAP
/* 只有 EP1 OUT 使用定时器。快中断与定时器中断均不嵌套，共享同一份进度快照。 */
static ULONG gap_observed;

/** @brief 在关中断状态下记录已确认的字节数，再开始一次空闲检测。 */
static inline void watch_gap(const WCH_ENDPOINT *slot, ULONG actual)
{
    gap_observed = actual;
    wch_hs_gap_start(slot->gap_us);
}
#endif
static TX_THREAD controller;
static TX_EVENT_FLAGS_GROUP events;
static _Alignas(16) UCHAR worker_stack[WCH_USBX_CONTROL_STACK_SIZE];
_Static_assert(sizeof(worker_stack) >= TX_MINIMUM_STACK, "USB control stack too small");
static _Alignas(4) UCHAR ep0[CONTROL_SIZE];
/* EP0 收发共用一块硬件缓冲。把 SETUP 和数据保存到下一次请求前，允许新 SETUP 打断旧传输。 */
static struct
{
    UCHAR setup[8], data[UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH];
    UINT received, remaining, offset, zlp, address;
    UINT ready, stalled;
} control;
static volatile UINT resetting;
static volatile ULONG bus_resets, setup_count;

static void connect_device(void);

/** @brief USBHS 无数据缓存。发布 DMA 地址和缓冲后再交出 ACK，完成后再读取数据。 */
static inline void dma_fence(void)
{
    __asm__ volatile("fence iorw, iorw" ::: "memory");
}

/** @brief 计算端点使能位。接收端点 15 使用位 31，移位前先转为无符号数。 */
static inline uint32_t endpoint_mask(const WCH_ENDPOINT *slot, UINT number)
{
    return (uint32_t)(slot->in ? USBHS_UEP0_T_EN : USBHS_UEP0_R_EN) << number;
}

/** @brief 只允许一个方向占用同一端点号。硬件每个端点的寄存器间隔为 4 字节。 */
static UINT create_endpoint(UX_SLAVE_ENDPOINT *ep)
{
    UINT address = ep->ux_slave_endpoint_descriptor.bEndpointAddress;
    UINT number = address & 0x7f;
    ULONG size = ep->ux_slave_endpoint_descriptor.wMaxPacketSize;
    UINT type = ep->ux_slave_endpoint_descriptor.bmAttributes & UX_MASK_ENDPOINT_TYPE;
    if (number >= ENDPOINTS || !size || size > 512 || endpoints[number].endpoint ||
        (number && type != UX_BULK_ENDPOINT && type != UX_INTERRUPT_ENDPOINT) ||
        (number && (size & 3u)))
        return UX_FUNCTION_NOT_SUPPORTED;
    WCH_ENDPOINT *slot = &endpoints[number];
    slot->endpoint = ep;
    slot->packet_size = size;
    slot->in = address & DIRECTION;
    slot->toggle = 0;
    ep->ux_slave_endpoint_ed = slot;
    if (number)
    {
        uintptr_t offset = 4u * number;
        slot->response = (volatile uint8_t *)((uintptr_t)(slot->in ? &USBHSD->UEP0_TX_CTRL
                                                                   : &USBHSD->UEP0_RX_CTRL) +
                                              offset);
        slot->length = (volatile uint16_t *)((uintptr_t)&USBHSD->UEP0_TX_LEN + offset);
        slot->dma[0] = (volatile uint32_t *)((uintptr_t)(slot->in ? &USBHSD->UEP1_TX_DMA
                                                                  : &USBHSD->UEP1_RX_DMA) +
                                             offset - 4);
        slot->dma[1] = (volatile uint32_t *)((uintptr_t)(slot->in ? &USBHSD->UEP1_RX_DMA
                                                                  : &USBHSD->UEP1_TX_DMA) +
                                             offset - 4);
        USBHSD->BUF_MODE |= USBHS_UEP0_BUF_MOD << number;
        *(volatile uint16_t *)((uintptr_t)&USBHSD->UEP0_MAX_LEN + offset) = size;
        *slot->response = NAK;
        USBHSD->ENDP_CONFIG |= endpoint_mask(slot, number);
    }
    return UX_SUCCESS;
}

/** @brief 由线程在关中断期间或由 USBHS ISR 装入下一包。 */
static inline void arm_packet(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    ULONG remaining = request->ux_slave_transfer_request_requested_length -
                      request->ux_slave_transfer_request_actual_length;
    UCHAR *data = remaining ? request->ux_slave_transfer_request_data_pointer +
                                  request->ux_slave_transfer_request_actual_length
                            : ep0;
    /* 硬件按 DATA0/1 选择两组 DMA 寄存器。未使用的另一组指向同一合法地址。 */
    slot->paired = remaining >= 2u * slot->packet_size;
    *slot->dma[slot->toggle != 0] = (uintptr_t)data;
    *slot->dma[slot->toggle == 0] =
        (uintptr_t)(remaining > slot->packet_size ? data + slot->packet_size : data);
    if (slot->in)
    {
        slot->last = remaining < slot->packet_size ? remaining : slot->packet_size;
        *slot->length = slot->last;
    }
    dma_fence();
    *slot->response = slot->toggle | AUTO_TOGGLE;
#ifdef WCH_USBHS_RX_GAP
    /* 新请求不等首包超时。清除 HALT 或暂停后续收时，已有整包需要重新计时。 */
    if (slot->gap_us && request->ux_slave_transfer_request_actual_length)
        watch_gap(slot, request->ux_slave_transfer_request_actual_length);
#endif
}

/** @brief 仅非零端点启用硬件自动翻转。成功事务才会切换双缓冲。
 *  @details 紧随整包的短包可能使 INT_ST 的 TOG_OK 已经变化。用端点自己的
 *  DATA 位和提交时的值比较。INT_BUSY 保证清标志前不会再成功提交下一包。
 */
static inline UINT packet_accepted(const WCH_ENDPOINT *slot)
{
    return (*slot->response ^ slot->toggle) & TOGGLE;
}

/** @brief 只有整笔请求完成才归还缓冲并唤醒调用线程。 */
static inline void complete(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
#ifdef WCH_USBHS_RX_GAP
    if (slot->gap_us)
        wch_hs_gap_stop();
#endif
    dma_fence();
    slot->active = UX_NULL;
    request->ux_slave_transfer_request_status = UX_TRANSFER_STATUS_COMPLETED;
    request->ux_slave_transfer_request_completion_code = UX_SUCCESS;
    tx_semaphore_put(&request->ux_slave_transfer_request_semaphore);
}

/** @brief 关中断等待协议引擎空闲或事务完成。超时先停止 DMA，再通知控制线程重连。
 *  @return 非零表示可以继续结算事务。零表示控制器已被隔离，禁止重新开放端点。
 */
static UINT wait_for_sie(void)
{
    for (UINT i = 0; i < 2048; ++i)
    {
        if ((USBHSD->MIS_ST & USBHS_UMS_SIE_FREE) ||
            (USBHSD->INT_FG & (USBHS_UIF_TRANSFER | USBHS_UIF_BUS_RST)))
            return 1;
    }
    /* 锁住所有端点，不能只把当前端点改成 NAK 就交还在途的 DMA 缓冲。
     * 先撤上拉并强制复位 SIE，保持复位直到工作线程已撤销所有 USBX 请求。 */
    resetting = SIE_RECOVERY;
#ifdef WCH_USBHS_RX_GAP
    wch_hs_gap_stop();
#endif
    NVIC_DisableIRQ(USBHS_IRQn);
    USBHSD->INT_EN = 0;
    USBHSD->CONTROL = USBHS_UC_CLR_ALL | USBHS_UC_RESET_SIE;
    USBHSD->ENDP_CONFIG = 0;
    dma_fence();
    uint8_t state = USBHSD->CONTROL;
    if ((state & (USBHS_UC_DMA_EN | USBHS_UC_RESET_SIE)) != USBHS_UC_RESET_SIE ||
        USBHSD->ENDP_CONFIG)
        wch_panic_detail(WCH_FAULT_USBHS_DMA, state);
    tx_event_flags_set(&events, RESET_EVENT, TX_OR);
    return 0;
}

/** @brief 在关中断期间暂停数据端点，结算已 ACK 但尚未进中断的包。
 *  @return 最后一包已经完成本次请求时返回非零。暂停本身不通知线程。
 */
static UINT pause_endpoint(WCH_ENDPOINT *slot)
{
    UX_SLAVE_TRANSFER *request = slot->active;
    if (!request || resetting)
        return 0;
    UINT finished = 0;
#ifdef WCH_USBHS_RX_GAP
    if (slot->gap_us)
        wch_hs_gap_stop();
#endif

    /* 先等正在处理的包结束，不能用软件保存的旧 DATA 位覆盖硬件翻转。
     * 改为 NAK 的同时也可能收到新令牌，写入后再确认一次才归还缓冲。 */
    if (!wait_for_sie())
        return 0;
    *slot->response |= NAK;
    dma_fence();
    if (!wait_for_sie())
        return 0;
    /* 超时与最后一次 ACK 可能重叠。INT_BUSY 在清标志前冻结下一笔事务。
     * 只消费本端点的完成通知，其他端点仍交给 ISR。 */
    if (USBHSD->INT_FG & USBHS_UIF_TRANSFER)
    {
        uint8_t status = USBHSD->INT_ST;
        if ((status & USBHS_UIS_ENDP_MASK) == (UINT)(slot - endpoints))
        {
            if (packet_accepted(slot))
            {
                UINT size = slot->in ? slot->last : USBHSD->RX_LEN;
                request->ux_slave_transfer_request_actual_length += size;
                slot->toggle ^= TOGGLE;
                finished = size < slot->packet_size ||
                           (request->ux_slave_transfer_request_actual_length ==
                                request->ux_slave_transfer_request_requested_length &&
                            !request->ux_slave_transfer_request_force_zlp);
            }
            USBHSD->INT_FG = USBHS_UIF_TRANSFER;
        }
    }
    *slot->response = slot->toggle |
                      (slot->endpoint->ux_slave_endpoint_state == UX_ENDPOINT_HALTED ? STALL : NAK);
    dma_fence();
    return finished;
}

#ifdef WCH_USBHS_RX_GAP
/** @brief 在统一中断入口检查 EP1 OUT，连续整包只更新快照，停稳 DMA 后才能交付。 */
void wch_hs_gap_elapsed(void)
{
    WCH_ENDPOINT *slot = &endpoints[1];
    UX_SLAVE_TRANSFER *request = slot->active;
    if (resetting || !request || !slot->gap_us ||
        slot->endpoint->ux_slave_endpoint_state == UX_ENDPOINT_HALTED ||
        (USBHSD->INT_FG & USBHS_UIF_BUS_RST))
        return;

    ULONG actual = request->ux_slave_transfer_request_actual_length;
    if (!actual)
        return;
    if (actual != gap_observed)
    {
        watch_gap(slot, actual);
        return;
    }

    /* 上次采样后可能又有一包获 ACK。由暂停路径结算长度和 DATA 位，若是续传的
     * 整包，按新偏移重新预装两组地址，避免在计时边界拆包或重复交付。 */
    UINT finished = pause_endpoint(slot);
    if (resetting || (USBHSD->INT_FG & USBHS_UIF_BUS_RST))
        return;
    if (!finished && request->ux_slave_transfer_request_actual_length != actual)
        arm_packet(slot, request);
    else
        complete(slot, request);
}
#endif

/** @brief 公共层撤销在途请求后，解除双缓冲和对应方向的使能。 */
static inline void disable_endpoint(WCH_ENDPOINT *slot)
{
    USBHSD->BUF_MODE &= ~(USBHS_UEP0_BUF_MOD << (slot - endpoints));
    USBHSD->ENDP_CONFIG &= ~endpoint_mask(slot, slot - endpoints);
}

static inline UINT high_speed_active(void)
{
    return (USBHSD->SPEED_TYPE & USBHS_USB_SPEED_TYPE) == USBHS_USB_SPEED_HIGH;
}

/** @brief 新 SETUP 或复位已挂起时不能提交上一个控制请求的响应。 */
static inline UINT control_interrupted(void)
{
    return USBHSD->INT_FG & (USBHS_UIF_BUS_RST | USBHS_UIF_SETUP_ACT);
}

#include "ux_dcd_wch_common.h"

/** @brief 确认本包和已预装的下一包均为整包后，释放 INT_BUSY 并回填空闲地址。
 *  @details 中断不嵌套，下次清标志前硬件只会使用已经预装的另一组 DMA。
 *  再下一包即使是短包也须预装地址，发送长度留到前一包完成时修改。
 */
static inline void advance_pair(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request, ULONG length)
{
    USBHSD->INT_FG = USBHS_UIF_TRANSFER;
    __asm__ volatile("" ::: "memory");
    slot->toggle ^= TOGGLE;
    request->ux_slave_transfer_request_actual_length += length;
    ULONG actual = request->ux_slave_transfer_request_actual_length;
    ULONG remaining = request->ux_slave_transfer_request_requested_length - actual;
    slot->paired = remaining >= 2u * length;
    if (remaining > length)
    {
        *slot->dma[slot->toggle == 0] =
            (uintptr_t)(request->ux_slave_transfer_request_data_pointer + actual + length);
        dma_fence();
    }
#ifdef WCH_USBHS_RX_GAP
    /* 两条中断路径都从这里续传。先回填空闲地址，只在首个整包后启动计时器。 */
    if (slot->gap_us && actual == length)
        watch_gap(slot, actual);
#endif
}

#ifdef WCH_USBHS_FAST_IRQ
/* 仅在同一次、不可嵌套的 USBHS 中断内，从快速入口交给完整入口。 */
static WCH_ENDPOINT *volatile finished_in;

UINT wch_usbhs_try_advance(void)
{
    uint8_t flags = USBHSD->INT_FG;
    UINT number = USBHSD->INT_ST & USBHS_UIS_ENDP_MASK;
    if ((flags & (USBHS_UIF_BUS_RST | USBHS_UIF_TRANSFER)) != USBHS_UIF_TRANSFER || !number ||
        number >= ENDPOINTS)
        return 0;
    WCH_ENDPOINT *slot = &endpoints[number];
    UX_SLAVE_TRANSFER *request = slot->active;
    if (!request || !packet_accepted(slot))
        return 0;
    ULONG length = slot->packet_size;
    if (!slot->paired)
    {
        /* 最后一个 IN 整包已获 ACK。先让本端点返回 NAK，再放行其他端点，
         * 使下一笔 DMA 与完整入口保存现场重叠。短包和 ZLP 仍走原路径。 */
        ULONG remaining = request->ux_slave_transfer_request_requested_length -
                          request->ux_slave_transfer_request_actual_length;
        if (slot->in && slot->last == length && remaining == length &&
            !request->ux_slave_transfer_request_force_zlp)
        {
            slot->toggle ^= TOGGLE;
            *slot->response = slot->toggle | NAK;
            USBHSD->INT_FG = USBHS_UIF_TRANSFER;
            finished_in = slot;
        }
        return 0;
    }
    /* OUT 短包提前结束请求。释放 INT_BUSY 前必须读完本包的 RX_LEN。 */
    if (!slot->in && USBHSD->RX_LEN != length)
        return 0;
    advance_pair(slot, request, length);
    return 1;
}
#endif

/** @brief 完成一个批量或中断事务。只在整个传输结束时通知 USBX。 */
static inline void data_done(UINT number)
{
    WCH_ENDPOINT *slot = &endpoints[number];
    UX_SLAVE_TRANSFER *request = slot->active;
    if (!request || !packet_accepted(slot))
    {
        USBHSD->INT_FG = USBHS_UIF_TRANSFER;
        return;
    }
    ULONG length = slot->in ? slot->last : USBHSD->RX_LEN;
    if (slot->paired && length == slot->packet_size)
    {
        advance_pair(slot, request, length);
        return;
    }
    slot->toggle ^= TOGGLE;
    request->ux_slave_transfer_request_actual_length += length;
    ULONG actual = request->ux_slave_transfer_request_actual_length;
    ULONG remaining = request->ux_slave_transfer_request_requested_length - actual;
    if (slot->in && length == slot->packet_size &&
        (remaining || request->ux_slave_transfer_request_force_zlp))
    {
        /* 只剩 IN 短尾包或零长度包，先改长度再释放协议引擎。 */
        slot->last = remaining;
        *slot->length = remaining;
        USBHSD->INT_FG = USBHS_UIF_TRANSFER;
        return;
    }
    *slot->response = slot->toggle | NAK;
    USBHSD->INT_FG = USBHS_UIF_TRANSFER;
    complete(slot, request);
}

/** @brief 接收控制写数据，校验完整长度后再把请求交给 USBX。 */
static void control_out(void)
{
    UINT length = USBHSD->RX_LEN;
    UINT total = control.setup[6] | (control.setup[7] << 8);
    if (control.setup[0] & DIRECTION)
    {
        USBHSD->UEP0_RX_CTRL = length ? STALL : NAK;
        return;
    }
    if (length > CONTROL_SIZE || total > sizeof(control.data) ||
        control.received + length > total ||
        (length < CONTROL_SIZE && control.received + length != total))
    {
        USBHSD->UEP0_RX_CTRL = STALL;
        USBHSD->UEP0_TX_CTRL = STALL;
        return;
    }
    dma_fence();
    memcpy(control.data + control.received, ep0, length);
    control.received += length;
    if (control.received < total)
        USBHSD->UEP0_RX_CTRL ^= TOGGLE;
    else
    {
        USBHSD->UEP0_RX_CTRL = NAK;
        control.ready = 1;
        tx_event_flags_set(&events, SETUP_EVENT, TX_OR);
    }
}

/** @brief 总线复位后仅开放 EP0。其余端点由 SET_CONFIGURATION 按描述符建立。 */
static void reset_device(void)
{
#ifdef WCH_USBHS_RX_GAP
    wch_hs_gap_stop();
#endif
    USBHSD->DEV_AD = 0;
    USBHSD->ENDP_CONFIG = 0;
    USBHSD->ENDP_TYPE = 0;
    USBHSD->BUF_MODE = 0;
    USBHSD->UEP0_MAX_LEN = sizeof(ep0);
    USBHSD->UEP0_DMA = (uintptr_t)ep0;
    USBHSD->UEP0_TX_LEN = 0;
    USBHSD->UEP0_TX_CTRL = NAK;
    USBHSD->UEP0_RX_CTRL = USBHS_UEP_R_RES_ACK;
    control.received = control.remaining = control.offset = control.zlp = control.address = 0;
    control.ready = 0;
}

/** @brief 控制传输、总线复位和挂起不占用批量传输的中断入口。 */
static __attribute__((noinline)) void control_irq(uint8_t flags, uint8_t status)
{
    if (flags & USBHS_UIF_BUS_RST)
    {
        resetting = BUS_RESET;
        ++bus_resets;
        reset_device();
        USBHSD->INT_FG = flags;
        tx_event_flags_set(&events, RESET_EVENT, TX_OR);
    }
    else if (flags & USBHS_UIF_TRANSFER)
    {
        UINT number = status & USBHS_UIS_ENDP_MASK;
        if (!number && (status & USBHS_UIS_TOKEN_MASK) == USBHS_UIS_TOKEN_IN)
        {
            if (control.remaining || control.zlp)
                control_in((USBHSD->UEP0_TX_CTRL ^ TOGGLE) & TOGGLE);
            else
            {
                USBHSD->UEP0_TX_CTRL = NAK;
                if (control.setup[0] & DIRECTION)
                    USBHSD->UEP0_RX_CTRL = TOGGLE;
                else if (control.address)
                {
                    USBHSD->DEV_AD = control.address & USBHS_MASK_USB_ADDR;
                    control.address = 0;
                }
            }
        }
        else if (!number && (status & USBHS_UIS_TOKEN_MASK) == USBHS_UIS_TOKEN_OUT &&
                 (status & USBHS_UIS_TOG_OK))
            control_out();
        USBHSD->INT_FG = USBHS_UIF_TRANSFER;
    }
    else if (flags & USBHS_UIF_SETUP_ACT)
    {
        ++setup_count;
        USBHSD->UEP0_TX_CTRL = TOGGLE | NAK;
        USBHSD->UEP0_RX_CTRL = TOGGLE | NAK;
        dma_fence();
        memcpy(control.setup, ep0, sizeof(control.setup));
        control.ready = control.received = 0;
        UINT length = control.setup[6] | (control.setup[7] << 8);
        if (!(control.setup[0] & DIRECTION) && length)
        {
            if (length > sizeof(control.data))
            {
                USBHSD->UEP0_TX_CTRL = STALL;
                USBHSD->UEP0_RX_CTRL = STALL;
            }
            else
                USBHSD->UEP0_RX_CTRL = TOGGLE;
        }
        else
        {
            control.ready = 1;
            tx_event_flags_set(&events, SETUP_EVENT, TX_OR);
        }
        USBHSD->INT_FG = USBHS_UIF_SETUP_ACT;
    }
    else
    {
        USBHSD->INT_FG = flags;
        if (flags & USBHS_UIF_SUSPEND)
            tx_event_flags_set(&events, POWER_EVENT, TX_OR);
    }
}

void wch_usbhs_isr(void)
{
    uint8_t flags = USBHSD->INT_FG;
#ifdef WCH_USBHS_FAST_IRQ
    WCH_ENDPOINT *slot = finished_in;
    if (slot)
    {
        /* 复位优先撤销旧请求。INT_ST 可能已属于下一次传输，不再清标志。 */
        finished_in = UX_NULL;
        if (!(flags & USBHS_UIF_BUS_RST))
        {
            UX_SLAVE_TRANSFER *request = slot->active;
            request->ux_slave_transfer_request_actual_length += slot->last;
            complete(slot, request);
            return;
        }
    }
#endif
    uint8_t status = USBHSD->INT_ST;
    UINT number = status & USBHS_UIS_ENDP_MASK;
    if ((flags & (USBHS_UIF_BUS_RST | USBHS_UIF_TRANSFER)) == USBHS_UIF_TRANSFER && number &&
        number < ENDPOINTS)
        data_done(number);
    else
        control_irq(flags, status);
}

/** @brief 在控制器保持复位且 USBHS 中断已禁用时，重新准备 PHY 和 EP0。 */
static void connect_device(void)
{
    USBHSD->CONTROL &= ~USBHS_UC_RESET_SIE;
    USBHSD->HOST_CTRL = USBHS_UH_PHY_SUSPENDM;
    USBHSD->CONTROL = USBHS_UC_DMA_EN | USBHS_UC_INT_BUSY | USBHS_UC_SPEED_HIGH;
    reset_device();
    USBHSD->INT_FG = 0xff;
    USBHSD->INT_EN =
        USBHS_UIE_SETUP_ACT | USBHS_UIE_TRANSFER | USBHS_UIE_BUS_RST | USBHS_UIE_SUSPEND;
    resetting = 0;
    NVIC_ClearPendingIRQ(USBHS_IRQn);
    NVIC_EnableIRQ(USBHS_IRQn);
    USBHSD->CONTROL |= USBHS_UC_DEV_PU_EN;
}

UINT wch_usbhs_start(void)
{
    UX_SLAVE_DCD *dcd = &_ux_system_slave->ux_system_slave_dcd;
    if (tx_event_flags_create(&events, "USBHS") != TX_SUCCESS)
        return UX_EVENT_ERROR;
    if (tx_thread_create(&controller, "USB control", worker, 0, worker_stack, sizeof(worker_stack),
                         3, 3, TX_NO_TIME_SLICE, TX_AUTO_START) != TX_SUCCESS)
        return UX_THREAD_ERROR;
    dcd->ux_slave_dcd_function = dispatch;
    dcd->ux_slave_dcd_controller_hardware = endpoints;
    dcd->ux_slave_dcd_status = UX_DCD_STATUS_OPERATIONAL;
    wch_usbhs_clock_init();
#ifdef WCH_USBHS_RX_GAP
    wch_hs_gap_init();
#endif
    USBHSD->CONTROL = USBHS_UC_CLR_ALL | USBHS_UC_RESET_SIE;
    /* 超过原厂要求的 10 us，不占用 ThreadX 的 SysTick。 */
    tx_thread_sleep(2);
    connect_device();
    return UX_SUCCESS;
}
