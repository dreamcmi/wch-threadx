/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs_burst_dma.c
 * @brief USBHS 突发 DMA 设备驱动，按芯片选择寄存器和中断。
 * @details 端点独立上报 DONE。EP1 OUT 和 EP2 IN 支持突发，其他数据端点逐包传输。
 *          各系列共用响应模式、DATA 翻转和取消流程，按板级配置选择空闲计时。
 *          等时端点使用单次 DATA0，IN 空闲时回零长包，OUT 有缓冲时才开放。
 */
#include "wch_usbhs.h"
/* MRS 可能按目录编译两份驱动。公共头已校验 IP 互斥，只为选中的 IP 生成代码。 */
#ifdef WCH_USBHS_BURST
#include "ux_device_stack.h"
#include "ux_system.h"
#include "ux_utility.h"
#include "wch_fault.h"
#ifdef WCH_USBHS_FAST_IRQ
#error "USBHS burst DMA requires the full ThreadX interrupt path"
#endif
#if (defined(WCH_USBX_H417) + defined(WCH_USBX_X315) + defined(WCH_USBX_CH585) +                   \
     defined(WCH_USBX_CH587) + defined(WCH_USBX_V205) + defined(WCH_USBX_V407) +                   \
     defined(WCH_USBX_CH564)) != 1
#error "Select one supported USBHS burst DMA register definition"
#endif
#if defined(WCH_USBX_HS2) && !defined(WCH_USBX_V407)
#error "USBHS2 requires CH32V407 or CH32V467"
#endif
#if defined(WCH_USBX_CH585) || defined(WCH_USBX_CH587)
#include "usbhs_regs_ch585.h"
#elif defined(WCH_USBX_CH564)
#include "usbhs_regs_ch564.h"
#else
#if defined(WCH_USBX_X315)
#include "ch32x3x5.h"
#include "ch32x3x5_usb.h"
#elif defined(WCH_USBX_V205)
#include "ch32v205.h"
#include "ch32v205_usb.h"
#elif defined(WCH_USBX_V407)
#include "ch32v4x7.h"
#include "ch32v4x7_usb.h"
#ifdef WCH_USBX_HS2
#define USBHSD USBHS2D
#define USBHS_IRQn USBHS2_IRQn
#else
#define USBHSD USBHS1D
#define USBHS_IRQn USBHS1_IRQn
#endif
#else
#include "ch32h417.h"
#include "ch32h417_usb.h"
#endif
#define HS_IRQ_DISABLE() NVIC_DisableIRQ(USBHS_IRQn)
#define HS_IRQ_CLEAR() NVIC_ClearPendingIRQ(USBHS_IRQn)
#define HS_IRQ_ENABLE() NVIC_EnableIRQ(USBHS_IRQn)
#endif
#include <string.h>

#if defined(WCH_USBHS_TX_AF) &&                                                                    \
    (!defined(WCH_USBX_H417) || !defined(UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT))
#error "USBHS TX alternate mapping requires H417 and direction-aware USBX endpoints"
#endif

enum
{
#ifdef WCH_USBHS_TX_AF
    /* 地址 9..15 和 1..7 共用发送寄存器，不能同时提交同组的两个 IN 请求。 */
    AF_OFFSET = USBHS_UDIS_EP_ID_MASK + 1,
#else
    AF_OFFSET = 0,
#endif
#ifdef UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT
    /* USBX 按地址计数，硬件按编号访问寄存器。表的后半段保存非零 IN 的独立状态。 */
    ENDPOINTS = USBHS_UDIS_EP_ID_MASK + 1,
    IN_OFFSET = ENDPOINTS,
#else
    ENDPOINTS = UX_MAX_DEVICE_ENDPOINTS + 1,
    IN_OFFSET = 0,
#endif
    /* 硬件长度为 16 位，选用 512 B 的整数倍，避免在分段边界插入短包。 */
    BURST_SIZE = 60u * 1024u,
    FRAME_MASK = USBHS_UD_FRAME_NO,
    TOGGLE = USBHS_UEP_T_TOG_DATA1,
    ACK = USBHS_UEP_T_RES_ACK,
    NAK = USBHS_UEP_T_RES_NAK,
    STALL = USBHS_UEP_T_RES_STALL
};

_Static_assert(UX_MAX_DEVICE_ENDPOINTS >= 2 &&
                   UX_MAX_DEVICE_ENDPOINTS <=
                       (1 + !!IN_OFFSET + !!AF_OFFSET) * USBHS_UDIS_EP_ID_MASK,
               "USBHS requires EP1/EP2 and supports endpoint numbers up to 7");
_Static_assert(TOGGLE == USBHS_UEP_R_TOG_DATA1 && ACK == USBHS_UEP_R_RES_ACK &&
                   NAK == USBHS_UEP_R_RES_NAK && STALL == USBHS_UEP_R_RES_STALL &&
                   USBHS_UEP_T_DONE == USBHS_UEP_R_DONE,
               "USBHS IN/OUT control bits must match");

typedef struct
{
    UX_SLAVE_ENDPOINT *endpoint;
    UX_SLAVE_TRANSFER *active;
    volatile uint8_t *response;
    volatile uint32_t *dma;
    volatile uint16_t *length;
    uint16_t packet_size;
    uint16_t last;
    uint8_t toggle;
    uint8_t in;
    uint8_t burst;
    uint8_t bad_length;
#ifdef WCH_USBHS_RX_GAP
    uint16_t observed;
#endif
#ifdef WCH_USBX_ISO
    uint8_t iso;
#endif
#ifdef WCH_USBHS_RX_GAP
    UINT gap_us;
#endif
} WCH_ENDPOINT;

static WCH_ENDPOINT endpoints[ENDPOINTS + IN_OFFSET + AF_OFFSET];
#include "../dcd_state.h"

static inline UINT high_speed_active(void)
{
    return USBHSD->MIS_ST & USBHS_UDMS_HS_MOD;
}

#ifdef WCH_USBX_ISO
_Static_assert(USBHS_UEP1_T_ISO_EN == (1u << 1) && USBHS_UEP7_T_ISO_EN == (1u << 7) &&
                   USBHS_UEP1_R_ISO_EN == (1u << 1) && USBHS_UEP7_R_ISO_EN == (1u << 7),
               "USBHS ISO bits must match physical endpoint numbers");

/** @brief 等时传输没有握手。只在 DMA 缓冲有效时开放本方向，不靠 NAK 阻止下一包。 */
static inline void iso_enable(WCH_ENDPOINT *slot, UINT enable)
{
    UINT bit = 1u << ((slot - endpoints) & USBHS_UDIS_EP_ID_MASK);
    volatile uint16_t *reg = slot->in ? &USBHSD->UEP_TX_EN : &USBHSD->UEP_RX_EN;
    if (enable)
        *reg |= bit;
    else
        *reg &= ~bit;
}

static inline UINT bus_reset_pending(void)
{
    return USBHSD->INT_FG & USBHS_UDIF_BUS_RST;
}

/** @brief 关中断且端点暂停时发布单次 DATA0。IN 空闲时回零长包，OUT 等应用提供缓冲。
 *  @param request 本周期请求。空指针表示切回空闲状态，不向 USBX 发布完成通知。
 */
static inline void iso_begin(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    slot->active = request;
    if (!request && !slot->in)
        return;
    /* OUT 提交时公共层已校验长度等于最大包长。空包不引用应用的缓冲。 */
    slot->last = request ? request->ux_slave_transfer_request_requested_length : 0;
    *slot->dma = (uintptr_t)(slot->last ? request->ux_slave_transfer_request_data_pointer : ep0);
    if (slot->in)
        *slot->length = slot->last;
    else
    {
        *(volatile uint16_t *)((uintptr_t)&USBHSD->UEP1_RX_SIZE + 4u * (slot - &endpoints[1])) =
            slot->last;
        *slot->length = 0;
    }
    /* 先发布地址和长度，再清 DONE 并使能。ISO 模式下 ACK 表示就绪，线上没有握手。 */
    dma_fence();
    *slot->response = ACK;
    dma_fence();
    iso_enable(slot, 1);
}
#endif

#ifdef WCH_USBHS_TX_AF
/** @brief 关中断时选择发送寄存器所属的地址。先停握手并还原各地址的 DATA 位。 */
static UINT select_tx(WCH_ENDPOINT *slot)
{
    if (!slot->in)
        return 1;
    UINT address = slot - &endpoints[IN_OFFSET];
    UINT bit = 1u << (address & USBHS_UDIS_EP_ID_MASK);
    if (!!(USBHSD->UEP_AF_MODE & bit) == !!(address & AF_OFFSET))
        return 1;
    WCH_ENDPOINT *peer = &endpoints[IN_OFFSET + (address ^ AF_OFFSET)];
    if (peer->active ||
        (peer->endpoint && peer->endpoint->ux_slave_endpoint_state == UX_ENDPOINT_HALTED))
        return 0;
    USBHSD->UEP_TX_TOG_AUTO &= ~bit;
    *slot->response = NAK | slot->toggle;
    dma_fence();
    USBHSD->UEP_AF_MODE ^= bit;
    USBHSD->UEP_TX_TOG_AUTO |= bit;
    return 1;
}
#endif

/** @brief 同号收发共用 MAX_LEN，DMA 地址、响应位和 DATA 翻转分别管理。 */
static UINT create_endpoint(UX_SLAVE_ENDPOINT *ep)
{
    UINT address = ep->ux_slave_endpoint_descriptor.bEndpointAddress;
    UINT number = address & 0x7f;
    ULONG size = ep->ux_slave_endpoint_descriptor.wMaxPacketSize;
    UINT type = ep->ux_slave_endpoint_descriptor.bmAttributes & UX_MASK_ENDPOINT_TYPE;
    WCH_ENDPOINT *slot = endpoint_slot(number, address & DIRECTION);
    if (!slot || !size || slot->endpoint)
        return UX_FUNCTION_NOT_SUPPORTED;
#ifdef WCH_USBX_ISO
    UINT iso = type == UX_ISOCHRONOUS_ENDPOINT;
    if (iso)
    {
        /* 每包重新装载字对齐的 DMA 地址，包长本身不必按字取整。 */
        if (!iso_descriptor_valid(ep, high_speed_active() ? 1024u : 1023u))
            return UX_FUNCTION_NOT_SUPPORTED;
    }
    else
#endif
    {
        if (size > 512 || (number && type != UX_BULK_ENDPOINT && type != UX_INTERRUPT_ENDPOINT) ||
            (number && (size & 3u)))
            return UX_FUNCTION_NOT_SUPPORTED;
    }
#ifdef UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT
#ifdef WCH_USBHS_TX_AF
    UINT logical = number;
    number &= USBHS_UDIS_EP_ID_MASK;
    if (logical >= AF_OFFSET && (type != UX_INTERRUPT_ENDPOINT || size > 64))
        return UX_FUNCTION_NOT_SUPPORTED;
#ifdef WCH_USBX_ISO
    /* AF 通知和普通 IN 共用一组控制位。等时 IN 不能与中断 IN 切换同一组寄存器。 */
    if (address & DIRECTION)
    {
        WCH_ENDPOINT *alternate = &endpoints[IN_OFFSET + (logical ^ AF_OFFSET)];
        if (alternate->endpoint && (iso || alternate->iso))
            return UX_FUNCTION_NOT_SUPPORTED;
    }
#endif
#endif
    WCH_ENDPOINT *peer = endpoint_slot(number, !(address & DIRECTION));
    if (slot < &endpoints[ENDPOINTS + IN_OFFSET] && peer->endpoint && peer->packet_size != size)
        return UX_FUNCTION_NOT_SUPPORTED;
#endif
    slot->endpoint = ep;
    slot->packet_size = size;
    slot->in = address & DIRECTION;
    slot->toggle = 0;
#ifdef WCH_USBX_ISO
    slot->iso = iso;
#endif
    ep->ux_slave_endpoint_ed = slot;
    if (number)
    {
        uintptr_t offset = 4u * number;
        slot->response = (volatile uint8_t *)((uintptr_t)(slot->in ? &USBHSD->UEP0_TX_CTRL
                                                                   : &USBHSD->UEP0_RX_CTRL) +
                                              offset);
        slot->length = (volatile uint16_t *)((uintptr_t)(slot->in ? &USBHSD->UEP0_TX_LEN
                                                                  : &USBHSD->UEP0_RX_LEN) +
                                             offset);
        slot->dma = (volatile uint32_t *)((uintptr_t)(slot->in ? &USBHSD->UEP1_TX_DMA
                                                               : &USBHSD->UEP1_RX_DMA) +
                                          offset - 4);
        TX_INTERRUPT_SAVE_AREA
        TX_DISABLE
#ifdef WCH_USBHS_TX_AF
        /* 通知端点不单独写共享 MAX_LEN、CTRL 和 DMA。数据端点负责初始化寄存器组。 */
        if (logical >= AF_OFFSET)
        {
            if (!resetting)
                USBHSD->UEP_TX_EN |= 1u << logical;
            TX_RESTORE
            return UX_SUCCESS;
        }
#endif
#ifdef UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT
        if (!peer->endpoint)
#endif
            *(volatile uint32_t *)((uintptr_t)&USBHSD->UEP0_MAX_LEN + offset) = size;
        *slot->response = NAK;
        if (!resetting)
        {
#ifdef WCH_USBX_ISO
            if (slot->iso)
            {
                /* EP1..7 的同步位与 FIFO 使能共用寄存器。保留其他端点的模式。
                 * 先关闭自动翻转，防止沿用原 AF 地址的 PID。 */
                UINT bit = 1u << number;
                slot->burst = 0;
#ifdef WCH_USBHS_RX_GAP
                slot->gap_us = 0;
#endif
                if (slot->in)
                {
#ifdef WCH_USBHS_TX_AF
                    USBHSD->UEP_AF_MODE &= ~bit;
#endif
                    USBHSD->UEP_TX_TOG_AUTO &= ~bit;
                    USBHSD->UEP_TX_ISO |= bit;
                }
                else
                {
                    USBHSD->UEP_RX_TOG_AUTO &= ~bit;
                    USBHSD->UEP_RX_ISO |= bit;
                }
                if (!bus_reset_pending())
                    iso_begin(slot, UX_NULL);
                TX_RESTORE
                return UX_SUCCESS;
            }
#endif
            if (slot->in)
            {
                USBHSD->UEP_TX_TOG_AUTO |= 1u << number;
                USBHSD->UEP_TX_EN |= 1u << number;
            }
            else
            {
                USBHSD->UEP_RX_TOG_AUTO |= 1u << number;
                USBHSD->UEP_RX_EN |= 1u << number;
            }
        }
        TX_RESTORE
    }
    return UX_SUCCESS;
}

/** @brief 在关中断时为数据端点提交 DMA。变长接收先收一包，首包前无需轮询。
 *  @details EP1/EP2 采用原厂 UHSIF_SLAVE 的累计收发。仅在上一段结束后改模式。
 *  单独提交 USBX 要求的 ZLP，禁止硬件给已知长度的 WinUSB 数据额外补零。
 */
static inline void arm_packet(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    ULONG remaining = request->ux_slave_transfer_request_requested_length -
                      request->ux_slave_transfer_request_actual_length;
    UCHAR *data = remaining ? request->ux_slave_transfer_request_data_pointer +
                                  request->ux_slave_transfer_request_actual_length
                            : ep0;
#ifdef WCH_USBHS_RX_GAP
    UINT used = request->ux_slave_transfer_request_actual_length;
#endif
    /* USBX 仍拥有整个连续缓冲。硬件长度寄存器为 16 位，分段不能截断地址偏移。 */
    if (remaining > BURST_SIZE)
        remaining = BURST_SIZE;
    UINT multi = remaining > 512 && slot->packet_size == 512;
    /* 前段可能仍锁存 DONE，改写突发位和 DMA 长度前先关闭握手。 */
    *slot->response = slot->toggle | NAK;
    slot->burst = 0;
    *slot->dma = (uintptr_t)data;
    if (slot->in)
    {
        if (slot == &endpoints[IN_OFFSET + 2])
        {
            slot->burst = multi;
            USBHSD->UEP_TX_BURST = slot->burst ? USBHS_UEP2_T_EN : 0;
        }
        slot->last = (slot->burst || remaining < slot->packet_size) ? remaining : slot->packet_size;
        *slot->length = slot->last;
    }
    else
    {
        /* 仅 EP1 采用突发和变长收包。其他 OUT 每次开放一包，不能改动 EP1 的状态。 */
        if (slot == &endpoints[1])
        {
#ifdef WCH_USBHS_RX_GAP
            slot->burst = multi && (!slot->gap_us || used);
#else
            slot->burst = multi;
#endif
            uint8_t burst = slot->burst ? USBHS_UEP1_R_EN : 0;
            /* 在 NAK 期间一起切换 EP1 的突发接收和响应模式。单包等待时恢复默认响应。 */
            USBHSD->UEP_RX_BURST = burst;
            USBHSD->UEP_RX_RES_MODE = burst;
        }
        slot->last = slot->burst ? remaining : slot->packet_size;
        /* 同号 RX_SIZE 紧跟 RX_LEN，清空上一次接收计数后再允许主机发送。 */
        *(volatile uint16_t *)((uintptr_t)&USBHSD->UEP1_RX_SIZE + 4u * (slot - &endpoints[1])) =
            slot->last;
        *slot->length = 0;
#ifdef WCH_USBHS_RX_GAP
        slot->observed = 0;
#endif
    }
    dma_fence();
    *slot->response = slot->toggle | ACK;
#ifdef WCH_USBHS_RX_GAP
    if (slot->gap_us && used)
        wch_hs_gap_start(slot->gap_us);
#endif
}

/** @brief DONE 锁存完成事务。预先读取本端点长度，再更新软件 DATA 位。 */
static inline UINT account_packet(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    ULONG size = slot->in ? slot->last : *slot->length;
    if (size > request->ux_slave_transfer_request_requested_length -
                   request->ux_slave_transfer_request_actual_length ||
        size > slot->last)
    {
        slot->bad_length = 1;
        slot->toggle = *slot->response & TOGGLE;
        return 1;
    }
    if (slot->burst)
    {
        /* 突发由硬件逐包翻转 PID。短包和补零包都可能改变最后的 DATA 位。 */
        slot->toggle = *slot->response & TOGGLE;
        request->ux_slave_transfer_request_actual_length += size;
        if (size == slot->last && request->ux_slave_transfer_request_actual_length <
                                      request->ux_slave_transfer_request_requested_length)
            return 0;
        return !slot->in || (size % slot->packet_size) ||
               !request->ux_slave_transfer_request_force_zlp;
    }
    request->ux_slave_transfer_request_actual_length += size;
    slot->toggle ^= TOGGLE;
    return size < slot->packet_size ||
           (request->ux_slave_transfer_request_actual_length ==
                request->ux_slave_transfer_request_requested_length &&
            !(slot->in && request->ux_slave_transfer_request_force_zlp));
}

/** @brief 只有整笔请求完成才归还缓冲并唤醒调用线程。 */
static inline void complete(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
#ifdef WCH_USBHS_RX_GAP
    if (slot == &endpoints[1])
        wch_hs_gap_stop();
#endif
    dma_fence();
    slot->active = UX_NULL;
    request->ux_slave_transfer_request_status =
        slot->bad_length ? UX_TRANSFER_STATUS_ABORT : UX_TRANSFER_STATUS_COMPLETED;
    request->ux_slave_transfer_request_completion_code =
        slot->bad_length ? UX_TRANSFER_BUFFER_OVERFLOW : UX_SUCCESS;
    tx_semaphore_put(&request->ux_slave_transfer_request_semaphore);
}

/** @brief 关中断等待协议引擎空闲或事务完成。超时先停止 DMA，再通知控制线程重连。
 *  @return 非零表示可以继续结算事务。零表示控制器已被隔离，禁止重新开放端点。
 */
static UINT wait_for_sie(void)
{
    UINT limit = 2048;
#ifdef WCH_USBX_ISO
    /* SIE 由所有端点共用。高速 1024 B 和全速 1023 B 的在途事务都必须等到包尾，
     * 全速时最大包可能接近 1 ms。 */
    limit = high_speed_active() ? 8192u : 131072u;
#endif
    for (UINT i = 0; i < limit; ++i)
    {
        if (USBHSD->MIS_ST & USBHS_UDMS_SIE_FREE)
            return 1;
    }
    /* 锁住所有端点，不能只把当前端点改成 NAK 就交还在途的 DMA 缓冲。
     * 先撤上拉并强制复位 SIE，保持复位直到工作线程已撤销所有 USBX 请求。 */
    resetting = SIE_RECOVERY;
#ifdef WCH_USBHS_RX_GAP
    wch_hs_gap_stop();
#endif
    HS_IRQ_DISABLE();
    USBHSD->INT_EN = 0;
    USBHSD->CONTROL = USBHS_UD_RST_LINK | USBHS_UD_RST_SIE;
    USBHSD->UEP_TX_EN = 0;
    USBHSD->UEP_RX_EN = 0;
    dma_fence();
    uint8_t state = USBHSD->CONTROL;
    if ((state & (USBHS_UD_DMA_EN | USBHS_UD_DEV_EN)) || USBHSD->UEP_TX_EN || USBHSD->UEP_RX_EN)
        wch_panic_detail(WCH_FAULT_USBHS_DMA, state);
    tx_event_flags_set(&events, RESET_EVENT, TX_OR);
    return 0;
}

#ifdef WCH_USBX_ISO
/** @brief 读取本次等时事务的字节数。空包、短包和整包都结束请求，不翻转 PID。 */
static inline void iso_result(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    UINT size = slot->in ? slot->last : *slot->length;
    slot->bad_length = size > request->ux_slave_transfer_request_requested_length;
    request->ux_slave_transfer_request_actual_length = slot->bad_length ? 0 : size;
}

/** @brief 关中断时停本方向，结算在途包并清 DONE。空闲包不会完成后续的请求。 */
static UINT iso_pause(WCH_ENDPOINT *slot)
{
    if (!wait_for_sie())
        return 0;
    iso_enable(slot, 0);
    dma_fence();
    if (!wait_for_sie())
        return 0;
    if (slot->active && !bus_reset_pending() && (*slot->response & USBHS_UEP_T_DONE))
        iso_result(slot, slot->active);
    *slot->response = NAK;
    dma_fence();
    return 1;
}
#endif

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
    if (slot == &endpoints[1])
        wch_hs_gap_stop();
#endif

    /* DONE 写 0 清除，写 1 保持。在 NAK 生效前后核对 SIE，不丢弃已确认的最后一包。 */
    if (!wait_for_sie())
        return 0;
    uint8_t pid = slot->burst ? (*slot->response & TOGGLE) : slot->toggle;
    *slot->response = USBHS_UEP_T_DONE | NAK | pid;
    dma_fence();
    if (!wait_for_sie())
        return 0;
    if (*slot->response & USBHS_UEP_T_DONE)
        finished = account_packet(slot, request);
    else if (slot->burst && !slot->in)
    {
        /* 未达到 RX_SIZE 也可能已有若干 ACK 的整包。SIE 空闲且 NAK 后取最终长度。 */
        ULONG size = *slot->length;
        if (size > request->ux_slave_transfer_request_requested_length -
                       request->ux_slave_transfer_request_actual_length ||
            size > slot->last || size % slot->packet_size)
        {
            slot->bad_length = 1;
            finished = 1;
        }
        else
        {
            request->ux_slave_transfer_request_actual_length += size;
            /* 未 DONE 时只有完整包。从提交 PID 和 ACK 数还原，避免 NAK 恰逢包尾。 */
            if ((size / slot->packet_size) & 1u)
                slot->toggle ^= TOGGLE;
            finished = request->ux_slave_transfer_request_actual_length ==
                       request->ux_slave_transfer_request_requested_length;
        }
    }
    *slot->response = slot->toggle |
                      (slot->endpoint->ux_slave_endpoint_state == UX_ENDPOINT_HALTED ? STALL : NAK);
    dma_fence();
    return finished;
}

#ifdef WCH_USBHS_RX_GAP
/** @brief 空闲计时到期时先判定 DMA 是否仍在前进。若遇到新的 DONE，交给 USBHS ISR。
 *  @details 两个中断经统一入口串行执行。只有停妥 DMA 后才能交出本次请求的缓冲。
 */
void wch_hs_gap_elapsed(void)
{
    WCH_ENDPOINT *slot = &endpoints[1];
    UX_SLAVE_TRANSFER *request = slot->active;
    if (resetting || !request || !slot->gap_us ||
        !request->ux_slave_transfer_request_actual_length ||
        (USBHSD->INT_FG & USBHS_UDIF_BUS_RST) || (*slot->response & USBHS_UEP_R_DONE))
        return;
    if (slot->burst)
    {
        uint16_t current = *slot->length;
        if (current != slot->observed)
        {
            slot->observed = current;
            wch_hs_gap_start(slot->gap_us);
            return;
        }
    }
    (void)pause_endpoint(slot);
    if (!resetting && !(USBHSD->INT_FG & USBHS_UDIF_BUS_RST))
        complete(slot, request);
}
#endif

/** @brief 公共层撤销在途请求后，清除本方向的使能、自动翻转和突发配置。 */
static inline void disable_endpoint(WCH_ENDPOINT *slot)
{
#ifdef WCH_USBX_ISO
    /* IN 无应用请求时仍会响应空包。撤销配置也要等它退出后再复用寄存器。 */
    if (slot->iso && slot->in && !resetting && !iso_pause(slot))
        return;
#endif
#ifdef UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT
    UINT number = slot - endpoints;
#ifdef WCH_USBHS_TX_AF
    if (number >= IN_OFFSET + AF_OFFSET)
    {
        USBHSD->UEP_TX_EN &= ~(1u << (number - IN_OFFSET));
        return;
    }
#endif
    UINT bit = 1u << (number & USBHS_UDIS_EP_ID_MASK);
#else
    UINT bit = 1u << (slot - endpoints);
#endif
    if (slot->in)
    {
        USBHSD->UEP_TX_EN &= ~bit;
#ifdef WCH_USBX_ISO
        USBHSD->UEP_TX_ISO &= ~bit;
#endif
        USBHSD->UEP_TX_TOG_AUTO &= ~bit;
        USBHSD->UEP_TX_BURST &= ~bit;
    }
    else
    {
        USBHSD->UEP_RX_EN &= ~bit;
#ifdef WCH_USBX_ISO
        USBHSD->UEP_RX_ISO &= ~bit;
#endif
        USBHSD->UEP_RX_TOG_AUTO &= ~bit;
        USBHSD->UEP_RX_BURST &= ~bit;
        USBHSD->UEP_RX_RES_MODE &= ~bit;
    }
}

/** @brief EP0 收到新事务或总线复位时，控制线程应放弃旧响应。 */
static inline __attribute__((always_inline)) UINT control_response_valid(ULONG setup)
{
    return !resetting && setup == setup_count &&
           !((USBHSD->INT_FG & USBHS_UDIF_BUS_RST) || (USBHSD->UEP0_RX_CTRL & USBHS_UEP_R_DONE));
}

static inline UINT bus_suspended(void)
{
    return !!(USBHSD->MIS_ST & USBHS_UDMS_SUSPEND);
}

static inline UINT ep0_rx_length(void)
{
    return USBHSD->UEP0_RX_LEN;
}

static inline void ep0_next_out(void)
{
    USBHSD->UEP0_RX_CTRL = ((USBHSD->UEP0_RX_CTRL ^ TOGGLE) & TOGGLE) | ACK;
}

#include "usbhs_common.h"

/** @brief 用端点 DONE 挂起传输，发布新 DMA 或 NAK 时一起清除 DONE。 */
static inline void data_done(WCH_ENDPOINT *slot)
{
    UX_SLAVE_TRANSFER *request = slot->active;
#ifdef WCH_USBX_ISO
    if (slot->iso)
    {
        /* DONE 锁存本包。先撤下应用的 DMA 缓冲，再允许下一帧的空包。 */
        iso_enable(slot, 0);
        dma_fence();
        if (resetting || bus_reset_pending())
        {
            *slot->response = NAK;
            return;
        }
        if (request)
            iso_result(slot, request);
        if (slot->in)
            iso_begin(slot, UX_NULL);
        else
            *slot->response = NAK;
        if (request)
            complete(slot, request);
        return;
    }
#endif
    if (!request || resetting)
    {
        *slot->response = NAK;
        return;
    }
#ifdef WCH_USBHS_RX_GAP
    if (slot->burst && !slot->gap_us)
#else
    if (slot->burst)
#endif
    {
        ULONG actual = request->ux_slave_transfer_request_actual_length;
        ULONG remaining = request->ux_slave_transfer_request_requested_length - actual;
        /* 单一请求内只切换连续段。保留硬件 PID，先关闭握手，再公布下一段 DMA。
         * 只有正常整段且仍有至少两个包才可接续。尾段和异常统一交回 USBX。 */
        if (remaining > (ULONG)slot->last + 512u && (slot->in || *slot->length == slot->last))
        {
            uint8_t pid = *slot->response & TOGGLE;
            UINT length = remaining - slot->last;
            if (length > BURST_SIZE)
                length = BURST_SIZE;
            actual += slot->last;
            *slot->response = pid | NAK;
            *slot->dma = (uintptr_t)(request->ux_slave_transfer_request_data_pointer + actual);
            if (slot->in)
                USBHSD->UEP2_TX_LEN = length;
            else
            {
                USBHSD->UEP1_RX_SIZE = length;
                USBHSD->UEP1_RX_LEN = 0;
            }
            dma_fence();
            *slot->response = pid | ACK;
            slot->toggle = pid;
            slot->last = length;
            request->ux_slave_transfer_request_actual_length = actual;
            return;
        }
    }
    if (account_packet(slot, request))
    {
        *slot->response = slot->toggle | NAK;
        complete(slot, request);
    }
    else
        arm_packet(slot, request);
}

/** @brief 总线复位后仅开放 EP0。其余端点由 SET_CONFIGURATION 按描述符建立。 */
static void reset_device(void)
{
#ifdef WCH_USBHS_RX_GAP
    wch_hs_gap_stop();
#endif
    USBHSD->DEV_AD = 0;
    USBHSD->UEP_TX_EN = USBHS_UEP0_T_EN;
    USBHSD->UEP_RX_EN = USBHS_UEP0_R_EN;
#ifdef WCH_USBHS_TX_AF
    USBHSD->UEP_AF_MODE = 0;
#endif
    USBHSD->UEP_TX_TOG_AUTO = 0;
    USBHSD->UEP_RX_TOG_AUTO = 0;
    USBHSD->UEP_TX_BURST = 0;
    USBHSD->UEP_TX_BURST_MODE = USBHS_UEP2_T_EN;
    USBHSD->UEP_RX_BURST = 0;
    USBHSD->UEP_RX_RES_MODE = 0;
    USBHSD->UEP_TX_ISO = 0;
    USBHSD->UEP_RX_ISO = 0;
    for (UINT number = 1; number < ENDPOINTS; ++number)
    {
        *(volatile uint8_t *)((uintptr_t)&USBHSD->UEP0_TX_CTRL + 4u * number) = NAK;
        *(volatile uint8_t *)((uintptr_t)&USBHSD->UEP0_RX_CTRL + 4u * number) = NAK;
    }
    USBHSD->UEP0_MAX_LEN = sizeof(ep0);
    USBHSD->UEP0_DMA = (uintptr_t)ep0;
    USBHSD->UEP0_TX_LEN = 0;
    USBHSD->UEP0_TX_CTRL = NAK;
    USBHSD->UEP0_RX_CTRL = USBHS_UEP_R_RES_ACK;
    control.received = control.remaining = control.offset = control.zlp = control.address = 0;
    control.ready = 0;
}

/** @brief 新 SETUP 使旧的控制传输失效，USBX 处理前保持 EP0 NAK。 */
static void setup_received(void)
{
    ++setup_count;
    USBHSD->UEP0_TX_CTRL = TOGGLE | NAK;
    USBHSD->UEP0_RX_CTRL = TOGGLE | NAK;
    dma_fence();
    memcpy(control.setup, ep0, sizeof(control.setup));
    control.ready = control.received = 0;
    setup_data_stage();
}

/** @brief 只在控制写的状态包发送完成后设置地址。 */
static void ep0_transaction(UINT in)
{
    if (!in)
    {
        uint8_t state = USBHSD->UEP0_RX_CTRL;
        USBHSD->UEP0_RX_CTRL = state & TOGGLE;
        if ((state | USBHSD->UEP0_RX_CTRL) & USBHS_UEP_R_SETUP_IS)
            setup_received();
        else
            control_out();
        return;
    }
    uint8_t toggle = USBHSD->UEP0_TX_CTRL & TOGGLE;
    USBHSD->UEP0_TX_CTRL = NAK;
    if (control.remaining || control.zlp)
        control_in(toggle ^ TOGGLE);
    else if (control.setup[0] & DIRECTION)
        USBHSD->UEP0_RX_CTRL = TOGGLE | ACK;
    else if (control.address)
    {
        USBHSD->DEV_AD = control.address & USBHS_UD_DEV_ADDR;
        control.address = 0;
    }
}

/** @brief INT_ST 指定方向和端点。TRANSFER 是只读汇总位，清本端点 DONE 即可。 */
void wch_usbhs_isr(void)
{
    uint8_t flags = USBHSD->INT_FG;
    if (flags & USBHS_UDIF_BUS_RST)
    {
        resetting = BUS_RESET;
        ++bus_resets;
        reset_device();
        USBHSD->INT_FG = USBHS_UDIF_BUS_RST;
        tx_event_flags_set(&events, RESET_EVENT, TX_OR);
    }
    else if (flags & USBHS_UDIF_TRANSFER)
    {
        uint8_t status = USBHSD->INT_ST;
        UINT number = status & USBHS_UDIS_EP_ID_MASK;
        UINT in = status & USBHS_UDIS_EP_DIR;
#ifdef WCH_USBHS_TX_AF
        if (in && (USBHSD->UEP_AF_MODE & (1u << number)))
            number += AF_OFFSET;
#endif
#ifdef UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT
        WCH_ENDPOINT *slot = endpoint_slot(number, in);
        if (!number)
            ep0_transaction(in);
        else if (slot && slot->endpoint && !!slot->in == !!in)
            data_done(slot);
        else
            *(volatile uint8_t *)((uintptr_t)(in ? &USBHSD->UEP0_TX_CTRL : &USBHSD->UEP0_RX_CTRL) +
                                  (number & USBHS_UDIS_EP_ID_MASK) * 4u) = NAK;
#else
        if (!number)
            ep0_transaction(in);
        else if (number < ENDPOINTS && endpoints[number].endpoint && !!endpoints[number].in == !!in)
            data_done(&endpoints[number]);
        else
            *(volatile uint8_t *)((uintptr_t)(in ? &USBHSD->UEP0_TX_CTRL : &USBHSD->UEP0_RX_CTRL) +
                                  number * 4u) = NAK;
#endif
    }
    else
    {
        USBHSD->INT_FG = flags;
        if (flags & USBHS_UDIF_SUSPEND)
            tx_event_flags_set(&events, POWER_EVENT, TX_OR);
    }
}

/** @brief 按各芯片 EVT 中 SimulateCDC 的顺序复位链路、配置端点并启动高速设备。 */
static void connect_device(void)
{
    USBHSD->CONTROL = USBHS_UD_RST_LINK | USBHS_UD_PHY_SUSPENDM;
    USBHSD->INT_EN = USBHS_UDIE_BUS_RST | USBHS_UDIE_SUSPEND | USBHS_UDIE_BUS_SLEEP |
                     USBHS_UDIE_LPM_ACT | USBHS_UDIE_TRANSFER | USBHS_UDIE_LINK_RDY;
    reset_device();
    USBHSD->BASE_MODE = USBHS_UD_SPEED_HIGH;
    USBHSD->INT_FG = 0xff;
    resetting = 0;
    HS_IRQ_CLEAR();
    dma_fence();
    USBHSD->CONTROL = USBHS_UD_DEV_EN | USBHS_UD_DMA_EN | USBHS_UD_LPM_EN | USBHS_UD_PHY_SUSPENDM;
    HS_IRQ_ENABLE();
}

UINT wch_usbhs_start(void)
{
    return start_usbhs(USBHS_UD_RST_LINK | USBHS_UD_RST_SIE);
}
#endif /* WCH_USBHS_BURST */
