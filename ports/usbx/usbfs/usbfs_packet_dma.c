/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs_packet_dma.c
 * @brief WCH USBFS 逐包 DMA 设备驱动，寄存器布局由所选控制器头文件提供。
 * @details 数据端点使用单缓冲，批量和中断传输由软件翻转 DATA 位，等时传输固定 DATA0。
 *          CH32V103 和 CH5xx 的收发握手共用控制字节，仅 CH5xx 的 SETUP 有独立状态位。
 */
#include "wch_usbfs.h"
#include "ux_device_stack.h"
#include "ux_system.h"
#include "ux_utility.h"
#include "wch_fault.h"
#if defined(WCH_USBX_X035) || defined(WCH_USBX_CH643)
#include "usbfs_regs_x035.h"
#elif defined(WCH_USBX_CH585) || defined(WCH_USBX_CH592) || defined(WCH_USBX_CH5XX) ||             \
    defined(WCH_USBX_V103)
#include "usbfs_regs_ch5xx.h"
#else
#include "usbfs_regs_ch32.h"
#endif
#include <string.h>

#ifndef WCH_FS_RESPONSE
#define WCH_FS_RESPONSE uint8_t
#endif

/* 快速续传只执行整数操作，内联检查和屏障，跨文件仅调用芯片层的计时器重启函数。 */
#ifdef WCH_USBFS_FAST_IRQ
#if !defined(WCH_USBX_H417) || !defined(Core_V3F) || defined(WCH_USER_MODE)
#error "USBFS fast IRQ requires CH32H417 V3F machine mode"
#endif
#define USBFS_FAST_INLINE static inline __attribute__((always_inline))
#else
#define USBFS_FAST_INLINE static inline
#endif

enum
{
    ENDPOINTS = 4,
    ACK = USBFS_UEP_T_RES_ACK,
    TOGGLE = USBFS_UEP_T_TOG,
    NAK = USBFS_UEP_T_RES_NAK,
    STALL = USBFS_UEP_T_RES_STALL
};

typedef struct
{
    UX_SLAVE_ENDPOINT *endpoint;
    UX_SLAVE_TRANSFER *active;
    volatile WCH_FS_RESPONSE *response;
    volatile WCH_DMA_ADDR *dma;
    volatile WCH_TX_LENGTH *length;
    uint16_t packet_size;
    uint16_t last;
    uint8_t toggle;
    uint8_t in;
    uint8_t mode;
#ifdef WCH_USBX_ISO
    uint8_t iso;
#endif
} WCH_ENDPOINT;

static WCH_ENDPOINT endpoints[ENDPOINTS];
#include "../dcd_state.h"

#ifdef WCH_USBFS_RX_GAP
/* 两个中断分配给同一个核，互不嵌套。线程也必须关中断后才能更改请求归属。 */
static UX_SLAVE_TRANSFER *gap_owner;

/** @brief 暂停、撤销或完成请求时停止计时，防止到期后再次归还同一块缓冲区。 */
static inline void gap_stop(void)
{
    wch_usbfs_gap_stop();
    gap_owner = UX_NULL;
}

/** @brief 只有 EP1 OUT 在满包后继续接收时需要计时，空请求保持阻塞。 */
USBFS_FAST_INLINE void gap_restart(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    if (slot == &endpoints[1] && !slot->in)
    {
        gap_owner = request;
        wch_usbfs_gap_restart();
    }
}
#endif

/** @brief EP1 和 EP3 的使能位在高半字节，EP2 的使能位在低半字节。 */
static volatile uint8_t *mode_register(UINT number)
{
    return number == 1 ? &FS_REG(UEP4_1_MOD) : &FS_REG(UEP2_3_MOD);
}

/** @brief H417 的 EP3 发送长度按半字写，其余端点按各 IP 的寄存器宽度写。 */
static inline void set_tx_length(WCH_ENDPOINT *slot, uint16_t length)
{
    slot->last = length;
#ifdef WCH_USBX_H417
    if (slot == &endpoints[3])
        FS_REG(UEP3_TX_LEN) = length;
    else
#endif
        *slot->length = (WCH_TX_LENGTH)length;
}

#ifdef WCH_USBX_ISO
/* USBFS 无逐端点接收长度上限寄存器。即使应用只要短包，也按硬件上限给每个
 * OUT 端点留独立缓冲，额外为 CRC 预留两个字节并将下一个 DMA 起点按字对齐。 */
#define ISO_RX_BYTES(n) (((n) + 2u + 3u) & ~3u)
#if defined(WCH_RAM_KB) && WCH_RAM_KB <= 10
/* 10 KiB 目标的 EP3 留给视频 IN，不能为它再常驻一份 1023 B 的接收区。 */
#define ISO_RX_EP3_BYTES 0u
#else
#define ISO_RX_EP3_BYTES ISO_RX_BYTES(USBFS_EP3_ISO_MAX)
#endif
static _Alignas(4) UCHAR iso_rx[2u * ISO_RX_BYTES(64u) + ISO_RX_EP3_BYTES];

/** @brief EP1、EP2 使用等大缓冲，EP3 位于末尾，部分 IP 允许接收 1023 字节。 */
static inline UCHAR *iso_rx_buffer(const WCH_ENDPOINT *slot)
{
    return iso_rx + (slot - &endpoints[1]) * ISO_RX_BYTES(64u);
}

/** @brief 端点已暂停或由 INT_BUSY 冻结时，提交一个服务周期的等时包。
 *  @param slot 等时端点，只开放所选方向，固定 DATA0，不收发握手。
 *  @param request 为空时恢复空闲状态，IN 发空包，OUT 保持关闭。
 */
static void iso_begin(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    slot->active = request;
    if (slot->in)
    {
        ULONG length = request ? request->ux_slave_transfer_request_requested_length : 0u;
        UCHAR *data = length ? request->ux_slave_transfer_request_data_pointer : ep0;
        *slot->dma = (WCH_DMA_ADDR)(uintptr_t)data;
        set_tx_length(slot, (uint16_t)length);
    }
    else
    {
        if (!request)
            return;
        *slot->dma = (WCH_DMA_ADDR)(uintptr_t)iso_rx_buffer(slot);
    }
    dma_fence();
    *slot->response = response_bits(slot, USBFS_UEP_T_RES_NONE);
    dma_fence();
    *mode_register(slot - endpoints) |= slot->mode;
}
#endif

/** @brief 每个端点号只占一个方向，单缓冲模式下 DMA 地址始终指向当前包。 */
static UINT create_endpoint(UX_SLAVE_ENDPOINT *ep)
{
    UINT address = ep->ux_slave_endpoint_descriptor.bEndpointAddress;
    UINT number = address & 0x7f;
    ULONG size = ep->ux_slave_endpoint_descriptor.wMaxPacketSize;
    UINT type = ep->ux_slave_endpoint_descriptor.bmAttributes & UX_MASK_ENDPOINT_TYPE;
    if (number >= ENDPOINTS || !size || endpoints[number].endpoint)
        return UX_FUNCTION_NOT_SUPPORTED;
#ifdef WCH_USBX_ISO
    UINT iso = type == UX_ISOCHRONOUS_ENDPOINT;
    if (iso)
    {
        if ((!ISO_RX_EP3_BYTES && number == 3 && !(address & DIRECTION)) ||
            !iso_descriptor_valid(ep, number == 3 ? USBFS_EP3_ISO_MAX : 64u))
            return UX_FUNCTION_NOT_SUPPORTED;
    }
    else
#endif
    {
        /* 直接接收的缓冲至少需要 min(最大包长 + 2, 64) 字节，只开放 64 B 的 OUT。
         * IN 可以是 CDC 通知端点，要求整包间距保持字对齐。 */
        if (size > 64 || (size & 3u) || (!(address & DIRECTION) && size != 64) ||
            (number && type != UX_BULK_ENDPOINT && type != UX_INTERRUPT_ENDPOINT))
            return UX_FUNCTION_NOT_SUPPORTED;
    }
    WCH_ENDPOINT *slot = &endpoints[number];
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
        slot->response =
            (volatile WCH_FS_RESPONSE *)((uintptr_t)(slot->in ? &FS_REG(UEP0_TX_CTRL)
                                                              : &FS_REG(UEP0_RX_CTRL)) +
                                         offset);
        slot->length = (volatile WCH_TX_LENGTH *)((uintptr_t)&FS_REG(UEP0_TX_LEN) + offset);
        slot->dma = (volatile WCH_DMA_ADDR *)((uintptr_t)&FS_REG(UEP0_DMA) + offset);
        slot->mode = (slot->in ? USBFS_UEP2_TX_EN : USBFS_UEP2_RX_EN) << ((number & 1u) * 4u);
        TX_INTERRUPT_SAVE_AREA
        TX_DISABLE
#ifdef WCH_USBX_ISO
        if (slot->iso)
        {
            if (!resetting)
                iso_begin(slot, UX_NULL);
        }
        else
#endif
        {
            *slot->response = response_bits(slot, NAK);
            if (!resetting)
                *mode_register(number) |= slot->mode;
        }
        TX_RESTORE
    }
    return UX_SUCCESS;
}

/** @brief 在临界区或 ISR 内先准备应用缓冲，再允许设备应答。 */
static inline void arm_packet(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    ULONG actual = request->ux_slave_transfer_request_actual_length;
    ULONG remaining = request->ux_slave_transfer_request_requested_length - actual;
    UCHAR *data = remaining ? request->ux_slave_transfer_request_data_pointer + actual : ep0;
    *slot->dma = (WCH_DMA_ADDR)(uintptr_t)data;
    if (slot->in)
        set_tx_length(slot, remaining < slot->packet_size ? remaining : slot->packet_size);
    dma_fence();
    *slot->response = response_bits(slot, slot->toggle);
}

/** @brief 按 INT_ST 判断事务。OUT 只接受与期望 DATA 位匹配的包，重传不计数。 */
USBFS_FAST_INLINE UINT packet_accepted(const WCH_ENDPOINT *slot, uint8_t status)
{
    if (FS_PACKET_NAK(status))
        return 0;
    UINT token = status & USBFS_UIS_TOKEN_MASK;
    return slot->in ? token == USBFS_UIS_TOKEN_IN
                    : token == USBFS_UIS_TOKEN_OUT && (status & USBFS_UIS_TOG_OK);
}

/** @brief 对已确认的包翻转 DATA 位。短包或最后的整包结束本次请求，按需追加 IN 零包。 */
static inline UINT account_packet(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    UINT size = slot->in ? slot->last : FS_REG(RX_LEN);
    slot->toggle ^= TOGGLE;
    request->ux_slave_transfer_request_actual_length += size;
    return size < slot->packet_size ||
           (request->ux_slave_transfer_request_actual_length ==
                request->ux_slave_transfer_request_requested_length &&
            !(slot->in && request->ux_slave_transfer_request_force_zlp));
}

/** @brief 发布实际长度和完成码后才归还缓冲并唤醒调用线程。 */
static inline void complete_status(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request, UINT status)
{
#ifdef WCH_USBFS_RX_GAP
    if (slot == &endpoints[1])
        gap_stop();
#endif
    dma_fence();
    slot->active = UX_NULL;
    request->ux_slave_transfer_request_status =
        status == UX_SUCCESS ? UX_TRANSFER_STATUS_COMPLETED : UX_TRANSFER_STATUS_ABORT;
    request->ux_slave_transfer_request_completion_code = status;
    tx_semaphore_put(&request->ux_slave_transfer_request_semaphore);
}

/** @brief 整笔请求成功完成，含批量请求的末包和空闲计时结束。 */
static inline void complete(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    complete_status(slot, request, UX_SUCCESS);
}

/** @brief 关中断等待协议引擎空闲或事务完成。超时先停止 DMA，再通知控制线程重连。
 *  @return 非零表示可以继续结算事务。零表示控制器已被隔离，禁止重新开放端点。
 */
static UINT wait_for_sie(void)
{
#if defined(WCH_USBX_ISO) && USBFS_EP3_ISO_MAX > 64
    /* EP3 单包最长 1023 字节，保留与 64 字节传输相同的每字节等待预算。 */
    const UINT limit = 32768u;
#else
    const UINT limit = 2048u;
#endif
    for (UINT i = 0; i < limit; ++i)
    {
        if ((FS_REG(MIS_ST) & USBFS_UMS_SIE_FREE) ||
            (FS_REG(INT_FG) & (USBFS_UIF_TRANSFER | USBFS_UIF_BUS_RST)))
            return 1;
    }
    /* 锁住所有端点，不能只把当前端点改成 NAK 就交还在途的 DMA 缓冲。
     * 先撤上拉并强制复位 SIE，保持复位直到工作线程已撤销所有 USBX 请求。 */
    resetting = SIE_RECOVERY;
#ifdef WCH_USBFS_RX_GAP
    gap_stop();
#endif
    FS_IRQ_DISABLE();
    FS_REG(INT_EN) = 0;
    FS_REG(UDEV_CTRL) = 0;
    FS_REG(BASE_CTRL) = USBFS_UC_CLR_ALL | USBFS_UC_RESET_SIE;
    FS_REG(UEP4_1_MOD) = 0;
    FS_REG(UEP2_3_MOD) = 0;
    dma_fence();
    uint8_t state = FS_REG(BASE_CTRL);
    if ((state & (USBFS_UC_DMA_EN | USBFS_UC_RESET_SIE)) != USBFS_UC_RESET_SIE ||
        FS_REG(UEP4_1_MOD) || FS_REG(UEP2_3_MOD))
        wch_panic_detail(WCH_FAULT_USBFS_DMA, state);
    tx_event_flags_set(&events, RESET_EVENT, TX_OR);
    return 0;
}

#ifdef WCH_USBX_ISO
/** @brief 在清 TRANSFER 前读取共享的 RX_LEN。OUT 只交付本包的有效负载。 */
static UINT iso_result(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    UINT length = slot->in ? slot->last : FS_REG(RX_LEN);
    if (length > request->ux_slave_transfer_request_requested_length)
    {
        request->ux_slave_transfer_request_actual_length = 0;
        return UX_TRANSFER_BUFFER_OVERFLOW;
    }
    if (!slot->in && length)
    {
        /* 先等 DMA 写入可见，再复制。清 TRANSFER 后下一包就可能覆盖暂存区。 */
        dma_fence();
        memcpy(request->ux_slave_transfer_request_data_pointer, iso_rx_buffer(slot), length);
    }
    request->ux_slave_transfer_request_actual_length = length;
    return UX_SUCCESS;
}

/** @brief 关中断期间停止等时端点，防止前一个周期的中断完成新请求。 */
static UINT iso_pause(WCH_ENDPOINT *slot)
{
    UINT number = (UINT)(slot - endpoints);
    if (!wait_for_sie())
        return 0;
    *mode_register(number) &= ~slot->mode;
    dma_fence();
    if (!wait_for_sie())
        return 0;
    if ((FS_REG(INT_FG) & (USBFS_UIF_TRANSFER | USBFS_UIF_BUS_RST)) == USBFS_UIF_TRANSFER)
    {
        uint8_t status = FS_REG(INT_ST);
        UINT token = slot->in ? USBFS_UIS_TOKEN_IN : USBFS_UIS_TOKEN_OUT;
        if ((status & (USBFS_UIS_TOKEN_MASK | USBFS_UIS_ENDP_MASK)) == (token | number))
        {
            if (slot->active && packet_accepted(slot, status))
                (void)iso_result(slot, slot->active);
            FS_REG(INT_FG) = USBFS_UIF_TRANSFER;
        }
    }
    return 1;
}

/** @brief 暂停等时端点后检查尚未处理的总线复位，避免在复位期间重新使能端点。 */
static inline UINT bus_reset_pending(void)
{
    return FS_REG(INT_FG) & USBFS_UIF_BUS_RST;
}
#endif

/** @brief 在关中断期间暂停数据端点，结算已 ACK 但尚未进中断的包。
 *  @return 最后一包已经完成本次请求时返回非零。暂停本身不通知线程。
 */
static UINT pause_endpoint(WCH_ENDPOINT *slot)
{
    UX_SLAVE_TRANSFER *request = slot->active;
#ifdef WCH_USBFS_RX_GAP
    if (slot == &endpoints[1])
        gap_stop();
#endif
    if (!request || resetting)
        return 0;
    UINT finished = 0;

    /* 先等正在处理的包结束，避免在数据包传输中途切换响应。
     * 改为 NAK 的同时也可能收到新令牌，写入后再确认一次才归还缓冲。 */
    if (!wait_for_sie())
        return 0;
    *slot->response |= response_bits(slot, NAK);
    dma_fence();
    if (!wait_for_sie())
        return 0;
    /* 超时与最后一次 ACK 可能重叠。INT_BUSY 在清标志前冻结下一笔事务。
     * 只消费本端点的完成通知，其他端点仍交给 ISR。 */
    if (FS_REG(INT_FG) & USBFS_UIF_TRANSFER)
    {
        uint8_t status = FS_REG(INT_ST);
        /* 只结算旧的 IN/OUT 令牌。SETUP_ACT 可与旧令牌共存，留给 EP0。 */
        if ((status & USBFS_UIS_TOKEN_MASK) != USBFS_UIS_TOKEN_SETUP &&
            (status & USBFS_UIS_ENDP_MASK) == (UINT)(slot - endpoints))
        {
            if (packet_accepted(slot, status))
                finished = account_packet(slot, request);
            FS_REG(INT_FG) = USBFS_UIF_TRANSFER;
        }
    }
    *slot->response = response_bits(
        slot, slot->toggle |
                  (slot->endpoint->ux_slave_endpoint_state == UX_ENDPOINT_HALTED ? STALL : NAK));
    dma_fence();
    return finished;
}

#ifdef WCH_USBFS_RX_GAP
/** @brief 到期时先 NAK 并等待 SIE，只有硬件不再写入时才能归还缓冲。
 *  @details 若暂停期间又确认了一满包且还有空间，继续原请求。短包、ZLP、收满或
 *           确实空闲时才完成。总线复位及 SIE 回收仍由控制线程撤销请求。
 */
void wch_usbfs_gap_isr(void)
{
    if (!wch_usbfs_gap_elapsed())
        return;
    WCH_ENDPOINT *slot = &endpoints[1];
    UX_SLAVE_TRANSFER *request = gap_owner;
    gap_owner = UX_NULL;
    if (!request || slot->active != request || !slot->endpoint || slot->in || resetting ||
        (FS_REG(INT_FG) & USBFS_UIF_BUS_RST) ||
        slot->endpoint->ux_slave_endpoint_state == UX_ENDPOINT_HALTED ||
        request->ux_slave_transfer_request_status != UX_TRANSFER_STATUS_PENDING)
        return;
    ULONG before = request->ux_slave_transfer_request_actual_length;
    if (!before || before >= request->ux_slave_transfer_request_requested_length)
        return;
    UINT finished = pause_endpoint(slot);
    if (resetting || (FS_REG(INT_FG) & USBFS_UIF_BUS_RST) || slot->active != request)
        return;
    if (!finished && request->ux_slave_transfer_request_actual_length > before)
    {
        arm_packet(slot, request);
        gap_restart(slot, request);
        return;
    }
    complete(slot, request);
}
#endif

/** @brief 在关中断的提交路径装载首包，后续由中断推进。 */
static inline void begin_transfer(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    slot->active = request;
    arm_packet(slot, request);
}

static inline void disable_endpoint(WCH_ENDPOINT *slot)
{
    *mode_register(slot - endpoints) &= ~slot->mode;
}

static inline UINT high_speed_active(void)
{
    return 0;
}

static inline UINT bus_suspended(void)
{
    return !!(FS_REG(MIS_ST) & USBFS_UMS_SUSPEND);
}

static inline void ep0_send(UINT length, uint8_t toggle)
{
    FS_REG(UEP0_TX_LEN) = length;
    dma_fence();
    ep0_tx(toggle);
}

static inline UINT ep0_rx_length(void)
{
    return FS_REG(RX_LEN);
}

static inline void ep0_next_out(void)
{
    FS_REG(UEP0_RX_CTRL) ^= USBFS_UEP_R_TOG;
}

/** @brief 先读中断标志，再按芯片的 SETUP 标识排除尚未处理的新控制请求。 */
static inline __attribute__((always_inline)) UINT control_response_valid(ULONG setup)
{
    uint8_t flags = FS_REG(INT_FG);
    return !resetting && setup == setup_count && !(flags & USBFS_UIF_BUS_RST) &&
           !((flags & USBFS_UIF_TRANSFER) && setup_pending(FS_REG(INT_ST)));
}

#include "../dcd_transfer.h"
#include "../dcd_control.h"

#ifdef WCH_USBFS_FAST_IRQ
/** @brief 纯 M 态下只续传连续的批量整包。短包、末包、复位和其他事件走完整入口。
 *  @details 入口已关中断，仅使用整数。清 TRANSFER 前 INT_BUSY 冻结事务，确认后
 *           先发布下一包 DMA 地址和 DATA 位，再解除冻结。此处不能调用内核服务。
 *  @return 已经确认并续传时返回 1。返回 0 时未修改请求和硬件。
 */
__attribute__((noinline)) UINT wch_usbfs_try_advance(void)
{
    uint8_t flags = FS_REG(INT_FG);
    /* 设备模式的 HST_SOF 不是中断源。其余设备异常事件留给常规入口。 */
    const uint8_t sources =
        USBFS_UIF_FIFO_OV | USBFS_UIF_SUSPEND | USBFS_UIF_TRANSFER | USBFS_UIF_BUS_RST;
    if ((flags & sources) != USBFS_UIF_TRANSFER || resetting)
        return 0;
    uint8_t status = FS_REG(INT_ST);
    UINT number = status & USBFS_UIS_ENDP_MASK;
    if (number != 1 && number != 2)
        return 0;
    WCH_ENDPOINT *slot = &endpoints[number];
    UX_SLAVE_TRANSFER *request = slot->active;
    if (!request || slot->in != (number == 2 ? DIRECTION : 0) || slot->packet_size != 64 ||
        !packet_accepted(slot, status) || (slot->in ? slot->last : FS_REG(RX_LEN)) != 64 ||
        request->ux_slave_transfer_request_status != UX_TRANSFER_STATUS_PENDING ||
        !slot->endpoint || slot->endpoint->ux_slave_endpoint_state == UX_ENDPOINT_HALTED)
        return 0;
    ULONG actual = request->ux_slave_transfer_request_actual_length;
    ULONG requested = request->ux_slave_transfer_request_requested_length;
    if (actual > requested || requested - actual < 128)
        return 0;
    slot->toggle ^= TOGGLE;
    request->ux_slave_transfer_request_actual_length = actual + 64;
    /* 连续两个 64 B 整包，IN 的 TX_LEN 和 last 均已是 64。 */
    *slot->dma = (uintptr_t)(request->ux_slave_transfer_request_data_pointer + actual + 64);
    dma_fence();
    *slot->response = response_bits(slot, slot->toggle);
    FS_REG(INT_FG) = USBFS_UIF_TRANSFER;
    gap_restart(slot, request);
    return 1;
}
#endif

/** @brief 完成一个数据事务。只在整个传输结束时通知 USBX。 */
static inline void data_done(UINT number, uint8_t status)
{
    WCH_ENDPOINT *slot = &endpoints[number];
    UX_SLAVE_TRANSFER *request = slot->active;
#ifdef WCH_USBX_ISO
    if (slot->iso)
    {
        /* 解除 INT_BUSY 前先恢复空闲状态，防止下一周期重发旧包或覆盖接收缓冲。 */
        if (request && packet_accepted(slot, status))
        {
            UINT result = iso_result(slot, request);
            if (slot->in)
                iso_begin(slot, UX_NULL);
            else
                disable_endpoint(slot);
            dma_fence();
            FS_REG(INT_FG) = USBFS_UIF_TRANSFER;
            complete_status(slot, request, result);
        }
        else
            FS_REG(INT_FG) = USBFS_UIF_TRANSFER;
        return;
    }
#endif
    if (request && packet_accepted(slot, status))
    {
        if (!account_packet(slot, request))
        {
            arm_packet(slot, request);
#ifdef WCH_USBFS_RX_GAP
            FS_REG(INT_FG) = USBFS_UIF_TRANSFER;
            gap_restart(slot, request);
            return;
#endif
        }
        else
        {
            *slot->response = response_bits(slot, slot->toggle | NAK);
            FS_REG(INT_FG) = USBFS_UIF_TRANSFER;
            complete(slot, request);
            return;
        }
    }
    /* INT_BUSY 在此之前禁止再收到同一端点的下一包。 */
    FS_REG(INT_FG) = USBFS_UIF_TRANSFER;
}

/** @brief 总线复位后仅开放 EP0。其余端点由 SET_CONFIGURATION 按描述符建立。 */
static void reset_device(void)
{
#ifdef WCH_USBFS_RX_GAP
    gap_stop();
#endif
    FS_REG(DEV_ADDR) = 0;
    FS_REG(UEP4_1_MOD) = 0;
    FS_REG(UEP2_3_MOD) = 0;
    disable_extra_endpoints();
    FS_REG(UEP0_DMA) = (WCH_DMA_ADDR)(uintptr_t)ep0;
    FS_REG(UEP0_TX_LEN) = 0;
    ep0_tx(NAK);
    ep0_rx(USBFS_UEP_R_RES_ACK);
    control.received = control.remaining = control.offset = control.zlp = control.address = 0;
    control.ready = 0;
}

/** @brief 新 SETUP 终止之前的 EP0 请求，等控制写收齐后才唤醒 USBX 线程。 */
static void setup_received(void)
{
    ++setup_count;
    ep0_tx(TOGGLE | NAK);
    ep0_rx(TOGGLE | NAK);
    dma_fence();
    control.ready = control.received = 0;
    /* USBFS 的 SETUP 固定写入 EP0 的 8 字节。和 EVT 一样按令牌分派，
     * 此时共享的 ENDP、RX_LEN 不作为数据端点编号和负载长度使用。 */
    memcpy(control.setup, ep0, sizeof(control.setup));
    setup_data_stage();
}

/** @brief 控制传输、总线复位和挂起不占用批量传输的中断入口。 */
static __attribute__((noinline)) void control_irq(uint8_t flags, uint8_t status)
{
    if (flags & USBFS_UIF_BUS_RST)
    {
        resetting = BUS_RESET;
        ++bus_resets;
        reset_device();
        FS_REG(INT_FG) = flags;
        tx_event_flags_set(&events, RESET_EVENT, TX_OR);
    }
    else if (flags & USBFS_UIF_TRANSFER)
    {
        if (setup_pending(status))
        {
#ifdef USBFS_SEPARATE_SETUP
            /* SETUP_ACT 可与上一笔 IN/OUT 同时挂起，按 EVT 的顺序分别清 TRANSFER。
             * 旧 EP0 已被新 SETUP 打断，不可再覆盖其 DMA 缓冲。 */
            if ((status & USBFS_UIS_TOKEN_MASK) != USBFS_UIS_TOKEN_MASK)
            {
                UINT number = status & USBFS_UIS_ENDP_MASK;
                if (number && number < ENDPOINTS)
                    data_done(number, status);
                else
                    FS_REG(INT_FG) = USBFS_UIF_TRANSFER;
            }
#endif
            setup_received();
        }
        else if (!(status & USBFS_UIS_ENDP_MASK))
        {
            switch (status & USBFS_UIS_TOKEN_MASK)
            {
            case USBFS_UIS_TOKEN_IN:
                if (control.remaining || control.zlp)
                    control_in((FS_REG(UEP0_TX_CTRL) ^ TOGGLE) & TOGGLE);
                else
                {
                    ep0_tx(NAK);
                    if (control.setup[0] & DIRECTION)
                        ep0_rx(TOGGLE);
                    else if (control.address)
                    {
                        FS_REG(DEV_ADDR) = control.address & 0x7f;
                        control.address = 0;
                    }
                }
                break;
            case USBFS_UIS_TOKEN_OUT:
                if (status & USBFS_UIS_TOG_OK)
                    control_out();
                break;
            }
        }
        FS_REG(INT_FG) = USBFS_UIF_TRANSFER;
    }
    else
    {
        FS_REG(INT_FG) = flags;
        if (flags & USBFS_UIF_SUSPEND)
            tx_event_flags_set(&events, POWER_EVENT, TX_OR);
    }
}

void wch_usbfs_isr(void)
{
    uint8_t flags = FS_REG(INT_FG);
    uint8_t status = FS_REG(INT_ST);
    UINT number = status & USBFS_UIS_ENDP_MASK;
    if ((flags & (USBFS_UIF_BUS_RST | USBFS_UIF_TRANSFER)) == USBFS_UIF_TRANSFER && number &&
        number < ENDPOINTS && !setup_pending(status))
        data_done(number, status);
    else
        control_irq(flags, status);
}

/** @brief 在控制器保持复位且 USBFS 中断已禁用时，重新准备 PHY 和 EP0。 */
static void connect_device(void)
{
    FS_REG(BASE_CTRL) = 0;
    FS_REG(BASE_CTRL) = USBFS_UC_DMA_EN | USBFS_UC_INT_BUSY;
    reset_device();
    dma_fence();
    FS_REG(INT_FG) = 0xff;
    FS_REG(INT_EN) = USBFS_UIE_TRANSFER | USBFS_UIE_BUS_RST | USBFS_UIE_SUSPEND;
    resetting = 0;
    FS_IRQ_CLEAR();
    FS_IRQ_ENABLE();
    FS_REG(BASE_CTRL) |= USBFS_UC_DEV_PU_EN;
    FS_REG(UDEV_CTRL) = USBFS_UD_PD_DIS | USBFS_UD_PORT_EN;
}

UINT wch_usbfs_start(void)
{
    UINT status = register_dcd("USBFS", "USBFS control");
    if (status != UX_SUCCESS)
        return status;
    wch_usbfs_clock_init();
#ifdef WCH_USBFS_RX_GAP
    wch_usbfs_gap_init();
#endif
    FS_REG(BASE_CTRL) = USBFS_UC_CLR_ALL | USBFS_UC_RESET_SIE;
    /* 超过原厂要求的 10 us，不占用 ThreadX 的 SysTick。 */
    tx_thread_sleep(2);
    connect_device();
    return UX_SUCCESS;
}
