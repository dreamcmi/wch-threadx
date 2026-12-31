/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs_pingpong_dma.c
 * @brief USBHS 乒乓 DMA 设备驱动，适用于 CH32V317WCU6。
 * @details 批量和中断端点按 DATA0/1 交替使用两组 DMA 地址。等时端点单缓冲收发一包。
 *          INT_BUSY 保护事务状态，整包可走快速中断入口。
 */
#include "wch_usbhs.h"
/* MRS 可能按目录编译两份驱动。公共头已校验 IP 互斥，只为选中的 IP 生成代码。 */
#ifdef WCH_USBHS_PINGPONG
#include "ux_device_stack.h"
#include "ux_system.h"
#include "ux_utility.h"
#include "wch_fault.h"
#include "ch32v30x.h"
#include "ch32v30x_usb.h"
#include <string.h>

enum
{
    /* USBX 的数据端点预算不含 EP0。双缓冲模式下一个编号只分配给一个方向。 */
    ENDPOINTS = UX_MAX_DEVICE_ENDPOINTS + 1,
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
                   ACK == USBHS_UEP_R_RES_ACK && NAK == USBHS_UEP_R_RES_NAK &&
                   STALL == USBHS_UEP_R_RES_STALL,
               "USBHS IN/OUT control bits must match");
#ifdef WCH_USBX_ISO
_Static_assert(USBHS_UEP0_T_TYPE == USBHS_UEP0_T_EN && USBHS_UEP0_R_TYPE == USBHS_UEP0_R_EN,
               "USBHS endpoint type and enable bits must match");
#endif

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
#ifdef WCH_USBX_ISO
    uint8_t iso;
#endif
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

#include "../dcd_state.h"

/** @brief 计算端点使能位。接收端点 15 使用位 31，移位前先转为无符号数。 */
static inline uint32_t endpoint_mask(const WCH_ENDPOINT *slot, UINT number)
{
    return (uint32_t)(slot->in ? USBHS_UEP0_T_EN : USBHS_UEP0_R_EN) << number;
}

static inline UINT high_speed_active(void)
{
    return (USBHSD->SPEED_TYPE & USBHS_USB_SPEED_TYPE) == USBHS_USB_SPEED_HIGH;
}

#ifdef WCH_USBX_ISO
/** @brief 端点已暂停或仍由 INT_BUSY 保护。空闲的 IN 固定回零长度包，OUT 按请求开放。 */
static inline void iso_begin(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    ULONG length = request ? request->ux_slave_transfer_request_requested_length : 0;
    slot->active = request;
    if (!slot->in && !request)
        return;
#ifdef WCH_USBHS_RX_GAP
    slot->gap_us = 0;
#endif
    *slot->dma[0] = (uintptr_t)(length ? request->ux_slave_transfer_request_data_pointer : ep0);
    if (slot->in)
        *slot->length = length;
    /* 等时单事务固定 DATA0，关闭自动翻转。先发布缓冲和长度，再接收令牌。 */
    *slot->response = ACK;
    dma_fence();
    USBHSD->ENDP_CONFIG |= endpoint_mask(slot, slot - endpoints);
}

static inline UINT bus_reset_pending(void)
{
    return USBHSD->INT_FG & USBHS_UIF_BUS_RST;
}
#endif

/** @brief 只允许一个方向占用同一端点号。硬件每个端点的寄存器间隔为 4 字节。 */
static UINT create_endpoint(UX_SLAVE_ENDPOINT *ep)
{
    UINT address = ep->ux_slave_endpoint_descriptor.bEndpointAddress;
    UINT number = address & 0x7f;
    ULONG size = ep->ux_slave_endpoint_descriptor.wMaxPacketSize;
    UINT type = ep->ux_slave_endpoint_descriptor.bmAttributes & UX_MASK_ENDPOINT_TYPE;
    if (number >= ENDPOINTS || !size || endpoints[number].endpoint)
        return UX_FUNCTION_NOT_SUPPORTED;
    /* 每个服务间隔只收发一包。直接比较原始字段，拒绝高速多事务编码。 */
    if (type == UX_ISOCHRONOUS_ENDPOINT)
    {
#ifdef WCH_USBX_ISO
        if (!iso_descriptor_valid(ep, high_speed_active() ? 1024u : 1023u))
            return UX_FUNCTION_NOT_SUPPORTED;
#else
        return UX_FUNCTION_NOT_SUPPORTED;
#endif
    }
    else if (size > 512 || (number && type != UX_BULK_ENDPOINT && type != UX_INTERRUPT_ENDPOINT) ||
             (number && (size & 3u)))
        return UX_FUNCTION_NOT_SUPPORTED;
    /* 另一端点的等时完成中断也会改 ENDP_CONFIG。禁止读改写期间被它或复位打断。 */
    TX_INTERRUPT_SAVE_AREA
    TX_DISABLE
    if (resetting)
    {
        TX_RESTORE
        return UX_TRANSFER_BUS_RESET;
    }
    WCH_ENDPOINT *slot = &endpoints[number];
    slot->endpoint = ep;
    slot->packet_size = size;
    slot->in = address & DIRECTION;
    slot->toggle = 0;
#ifdef WCH_USBX_ISO
    slot->iso = type == UX_ISOCHRONOUS_ENDPOINT;
#endif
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
        *(volatile uint16_t *)((uintptr_t)&USBHSD->UEP0_MAX_LEN + offset) = size;
#ifdef WCH_USBX_ISO
        if (slot->iso)
        {
            /* 手册 22.2.2.2～3。等时端点用单缓冲，不在 SOF 时重装地址和长度。
             * OUT 忽略接收应答位，只有提交 DMA 地址后才允许使能端点。 */
            USBHSD->BUF_MODE &=
                ~((uint32_t)(USBHS_UEP0_BUF_MOD | USBHS_UEP0_ISO_BUF_MOD) << number);
            USBHSD->ENDP_TYPE |= endpoint_mask(slot, number);
            if (slot->in)
                iso_begin(slot, UX_NULL);
        }
        else
#endif
        {
            USBHSD->BUF_MODE |= USBHS_UEP0_BUF_MOD << number;
            *slot->response = NAK;
            USBHSD->ENDP_CONFIG |= endpoint_mask(slot, number);
        }
    }
    TX_RESTORE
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

/** @brief 批量和中断端点启用硬件自动翻转。成功事务才会切换双缓冲。
 *  @details 紧随整包的短包可能使 INT_ST 的 TOG_OK 已经变化。用端点自己的
 *  DATA 位和提交时的值比较。INT_BUSY 保证清标志前不会再成功提交下一包。
 */
static inline UINT packet_accepted(const WCH_ENDPOINT *slot)
{
    return (*slot->response ^ slot->toggle) & TOGGLE;
}

/** @brief 只有整笔请求完成才归还缓冲并唤醒调用线程。 */
static inline void complete_request(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request, UINT status)
{
#ifdef WCH_USBHS_RX_GAP
    if (slot->gap_us)
        wch_hs_gap_stop();
#endif
    dma_fence();
    slot->active = UX_NULL;
    request->ux_slave_transfer_request_status = UX_TRANSFER_STATUS_COMPLETED;
    request->ux_slave_transfer_request_completion_code = status;
    tx_semaphore_put(&request->ux_slave_transfer_request_semaphore);
}

static inline void complete(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    complete_request(slot, request, UX_SUCCESS);
}

/** @brief 关中断等待协议引擎空闲或事务完成。超时先停止 DMA，再通知控制线程重连。
 *  @return 非零表示可以继续结算事务。零表示控制器已被隔离，禁止重新开放端点。
 */
static UINT wait_for_sie(void)
{
    UINT limit = 2048;
#ifdef WCH_USBX_ISO
    /* 全速 1023 B 等时事务可能占用近 1 ms，取消其他端点也要等同一 SIE。 */
    if (!high_speed_active())
        limit = 65536;
#endif
    for (UINT i = 0; i < limit; ++i)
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

#ifdef WCH_USBX_ISO
/** @brief 等时 OUT 忽略 NAK。暂停端点时关闭对应方向，再检查协议引擎。 */
static inline void iso_stop(WCH_ENDPOINT *slot)
{
    USBHSD->ENDP_CONFIG &= ~endpoint_mask(slot, slot - endpoints);
    dma_fence();
}

/** @brief 等时事务不翻转 DATA 位，按完成中断的端点号和令牌判断方向。 */
static inline UINT iso_matches(const WCH_ENDPOINT *slot, uint8_t status)
{
    UINT token = slot->in ? USBHS_UIS_TOKEN_IN : USBHS_UIS_TOKEN_OUT;
    return (status & (USBHS_UIS_ENDP_MASK | USBHS_UIS_TOKEN_MASK)) ==
           (token | (UINT)(slot - endpoints));
}

/** @brief 已回到空闲状态。清除完成中断前读取共享的 RX_LEN，保留短包和零长度包。 */
static inline UINT iso_result(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    UINT result = UX_SUCCESS;
    if (request)
    {
        ULONG limit = request->ux_slave_transfer_request_requested_length;
        ULONG length = slot->in ? limit : USBHSD->RX_LEN;
        request->ux_slave_transfer_request_actual_length = length > limit ? limit : length;
        if (length > limit)
            result = UX_TRANSFER_BUFFER_OVERFLOW;
    }
    /* ISO_ACT 只表示开始。CRC 错误的 OUT 不会置 TRANSFER，不能交给 USBX。 */
    USBHSD->INT_FG = USBHS_UIF_TRANSFER | USBHS_UIF_ISO_ACT;
    return result;
}

/** @brief 禁止后续等时令牌并结清本端点的在途事务，避免空包中断完成下一笔请求。 */
static UINT iso_pause(WCH_ENDPOINT *slot)
{
    if (resetting || !wait_for_sie())
        return 0;
    iso_stop(slot);
    if (!wait_for_sie() || bus_reset_pending())
        return 0;
    if ((USBHSD->INT_FG & USBHS_UIF_TRANSFER) && iso_matches(slot, USBHSD->INT_ST))
        (void)iso_result(slot, slot->active);
    /* 关闭端点前已开始的 DMA 可能刚刚完成，先同步再允许调用者复用缓冲。 */
    dma_fence();
    return 1;
}
#endif

/** @brief 在关中断期间暂停数据端点，结算已完成但尚未进中断的包。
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

/** @brief 公共层撤销在途请求后，关闭端点并清除缓冲模式和等时类型。 */
static inline void disable_endpoint(WCH_ENDPOINT *slot)
{
#ifdef WCH_USBX_ISO
    /* 销毁前还要撤销没有 USBX 请求的空闲 IN 包。 */
    if (slot->iso && slot->in)
        (void)iso_pause(slot);
#endif
    USBHSD->ENDP_CONFIG &= ~endpoint_mask(slot, slot - endpoints);
    USBHSD->BUF_MODE &= ~(USBHS_UEP0_BUF_MOD << (slot - endpoints));
#ifdef WCH_USBX_ISO
    USBHSD->ENDP_TYPE &= ~endpoint_mask(slot, slot - endpoints);
#endif
}

/** @brief 新 SETUP 或复位已挂起时不能提交上一个控制请求的响应。 */
static inline __attribute__((always_inline)) UINT control_response_valid(ULONG setup)
{
    return !resetting && setup == setup_count &&
           !(USBHSD->INT_FG & (USBHS_UIF_BUS_RST | USBHS_UIF_SETUP_ACT));
}

static inline UINT bus_suspended(void)
{
    return !!(USBHSD->MIS_ST & USBHS_UMS_SUSPEND);
}

static inline UINT ep0_rx_length(void)
{
    return USBHSD->RX_LEN;
}

static inline void ep0_next_out(void)
{
    USBHSD->UEP0_RX_CTRL ^= TOGGLE;
}

#include "usbhs_common.h"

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
#ifdef WCH_USBX_ISO
    /* 等时包没有 ACK 和 DATA 翻转，始终由统一中断入口处理。 */
    if (slot->iso)
        return 0;
#endif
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

/** @brief 结算数据端点事务。只在整个传输结束时通知 USBX。 */
static inline void data_done(uint8_t status)
{
    WCH_ENDPOINT *slot = &endpoints[status & USBHS_UIS_ENDP_MASK];
    UX_SLAVE_TRANSFER *request = slot->active;
#ifdef WCH_USBX_ISO
    if (slot->iso)
    {
        if (iso_matches(slot, status))
        {
            if (!slot->in)
                iso_stop(slot);
            else if (request)
                iso_begin(slot, UX_NULL);
            UINT result = iso_result(slot, request);
            if (request)
                complete_request(slot, request, result);
        }
        else
            USBHSD->INT_FG = USBHS_UIF_TRANSFER | USBHS_UIF_ISO_ACT;
        return;
    }
#endif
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
        setup_data_stage();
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
        data_done(status);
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
    return start_usbhs(USBHS_UC_CLR_ALL | USBHS_UC_RESET_SIE);
}
#endif /* WCH_USBHS_PINGPONG */
