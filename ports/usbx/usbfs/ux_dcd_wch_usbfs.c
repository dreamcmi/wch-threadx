/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ux_dcd_wch_usbfs.c
 * @brief WCH USBFS 设备控制器。EP0 在工作线程分派请求，数据端点直接 DMA。
 */
#ifdef WCH_USBX_FS
#include "ux_dcd_wch_usbfs.h"
#include "ux_device_stack.h"
#include "ux_system.h"
#include "ux_utility.h"
#include "wch_fault.h"
#ifdef WCH_USBX_H417
#include "ch32h417.h"
#include "ch32h417_usb.h"
#else
#include "ch32v30x.h"
#include "ch32v30x_usb.h"
#endif
#include <string.h>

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
    RESET_EVENT = 1,
    SETUP_EVENT = 2,
    POWER_EVENT = 4,
    BUS_RESET = 1,
    SIE_RECOVERY = 2,
    CONTROL_SIZE = 64,
    ENDPOINTS = 4,
    DIRECTION = 0x80,
    TOGGLE = USBFS_UEP_T_TOG,
    NAK = USBFS_UEP_T_RES_NAK,
    STALL = USBFS_UEP_T_RES_STALL
};

_Static_assert(TOGGLE == USBFS_UEP_R_TOG && NAK == USBFS_UEP_R_RES_NAK &&
                   STALL == USBFS_UEP_R_RES_STALL,
               "USBFS IN/OUT control bits must match");

/* H417 的 EP1、EP2 发送长度寄存器为字节，EP3 仍按半字访问。 */
#ifdef WCH_USBX_H417
typedef uint8_t WCH_TX_LENGTH;
#else
typedef uint16_t WCH_TX_LENGTH;
#endif

typedef struct
{
    UX_SLAVE_ENDPOINT *endpoint;
    UX_SLAVE_TRANSFER *active;
    volatile uint8_t *response;
    volatile uint32_t *dma;
    volatile WCH_TX_LENGTH *length;
    uint16_t packet_size;
    uint16_t last;
    uint8_t toggle;
    uint8_t in;
    uint8_t mode;
#ifdef WCH_USBFS_ISO_IN
    uint8_t iso_in;
#endif
} WCH_ENDPOINT;

static WCH_ENDPOINT endpoints[ENDPOINTS];
static TX_THREAD controller;
static TX_EVENT_FLAGS_GROUP events;
#ifdef WCH_USBX_H417
/* V3F 硬浮点构建为 EP0 分派和异步抢占保留完整栈帧。 */
static _Alignas(16) UCHAR worker_stack[4096];
#elif defined(__OPTIMIZE__)
static _Alignas(16) UCHAR worker_stack[1024];
#else
/* 未优化的 USBX 控制请求分派调用层次较深，须留出异步抢占的完整帧。 */
static _Alignas(16) UCHAR worker_stack[1536];
#endif
_Static_assert(sizeof(worker_stack) >= TX_MINIMUM_STACK, "USBFS control stack too small");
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

#ifdef WCH_USBX_H417
/* 两个中断均分配给 V3F，互不嵌套。线程也必须关中断后才能更改请求归属。 */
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

/** @brief USBFS 无数据缓存。发布 DMA 地址和缓冲后再交出 ACK，完成后再读取数据。 */
USBFS_FAST_INLINE void dma_fence(void)
{
    __asm__ volatile("fence iorw, iorw" ::: "memory");
}

/** @brief EP1 和 EP3 的使能位在高半字节，EP2 的使能位在低半字节。 */
static volatile uint8_t *mode_register(UINT number)
{
    return number == 1 ? &USBFSD->UEP4_1_MOD : &USBFSD->UEP2_3_MOD;
}

#ifdef WCH_USBFS_ISO_IN
/** @brief H417 P1 固定使用 DATA0 且不等待 ACK。没有排队数据时发送空包，避免重放旧缓冲。 */
static void iso_arm(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    ULONG length = request ? request->ux_slave_transfer_request_requested_length : 0u;
    slot->last = (uint16_t)length;
    *slot->dma = (uintptr_t)(length ? request->ux_slave_transfer_request_data_pointer : ep0);
    if (slot == &endpoints[3])
        USBFSD->UEP3_TX_LEN = slot->last;
    else
        *slot->length = (WCH_TX_LENGTH)slot->last;
    dma_fence();
    *slot->response = USBFS_UEP_T_RES_NONE;
}
#endif

/** @brief 每个端点号只占一个方向，单缓冲模式下 DMA 地址始终指向当前包。 */
static UINT create_endpoint(UX_SLAVE_ENDPOINT *ep)
{
    UINT address = ep->ux_slave_endpoint_descriptor.bEndpointAddress;
    UINT number = address & 0x7f;
    ULONG size = ep->ux_slave_endpoint_descriptor.wMaxPacketSize;
    UINT type = ep->ux_slave_endpoint_descriptor.bmAttributes & UX_MASK_ENDPOINT_TYPE;
    /* USBFS 接收缓冲至少需要 min(最大包长 + 2, 64) 字节，只开放 64 B 的 OUT。
     * IN 可以是 CDC 通知端点，要求整包间距保持字对齐。 */
    if (number >= ENDPOINTS || !size || endpoints[number].endpoint)
        return UX_FUNCTION_NOT_SUPPORTED;
#ifdef WCH_USBFS_ISO_IN
    UINT iso_in = type == UX_ISOCHRONOUS_ENDPOINT;
    if (iso_in)
    {
        /* CH32H417RM §26.2.2。只有 EP3 可发送超过 64 B 的全速等时包。 */
        if (!number || !(address & DIRECTION) || size > (number == 3 ? 1023u : 64u) ||
            size > UX_SLAVE_REQUEST_DATA_MAX_LENGTH)
            return UX_FUNCTION_NOT_SUPPORTED;
    }
    else
#endif
        if (size > 64 || (size & 3u) || (!(address & DIRECTION) && size != 64) ||
            (number && type != UX_BULK_ENDPOINT && type != UX_INTERRUPT_ENDPOINT))
        return UX_FUNCTION_NOT_SUPPORTED;
    WCH_ENDPOINT *slot = &endpoints[number];
    slot->endpoint = ep;
    slot->packet_size = size;
    slot->in = address & DIRECTION;
    slot->toggle = 0;
#ifdef WCH_USBFS_ISO_IN
    slot->iso_in = iso_in;
#endif
    ep->ux_slave_endpoint_ed = slot;
    if (number)
    {
        uintptr_t offset = 4u * number;
        slot->response = (volatile uint8_t *)((uintptr_t)(slot->in ? &USBFSD->UEP0_TX_CTRL
                                                                   : &USBFSD->UEP0_RX_CTRL) +
                                              offset);
        slot->length = (volatile WCH_TX_LENGTH *)((uintptr_t)&USBFSD->UEP0_TX_LEN + offset);
        slot->dma = (volatile uint32_t *)((uintptr_t)&USBFSD->UEP0_DMA + offset);
        slot->mode = (slot->in ? USBFS_UEP2_TX_EN : USBFS_UEP2_RX_EN) << ((number & 1u) * 4u);
        TX_INTERRUPT_SAVE_AREA
        TX_DISABLE
#ifdef WCH_USBFS_ISO_IN
        if (slot->iso_in)
            iso_arm(slot, UX_NULL);
        else
#endif
            *slot->response = NAK;
        if (!resetting)
            *mode_register(number) |= slot->mode;
        TX_RESTORE
    }
    return UX_SUCCESS;
}

/** @brief 在临界区或 ISR 内先准备应用缓冲，再允许设备应答。 */
static inline void arm_packet(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    ULONG actual = request->ux_slave_transfer_request_actual_length;
    ULONG remaining = request->ux_slave_transfer_request_requested_length - actual;
    *slot->dma =
        (uintptr_t)(remaining ? request->ux_slave_transfer_request_data_pointer + actual : ep0);
    if (slot->in)
    {
        slot->last = remaining < slot->packet_size ? remaining : slot->packet_size;
#ifdef WCH_USBX_H417
        if (slot == &endpoints[3])
            USBFSD->UEP3_TX_LEN = slot->last;
        else
#endif
            *slot->length = slot->last;
    }
    dma_fence();
    *slot->response = slot->toggle;
}

/** @brief 按 INT_ST 判断事务。OUT 只接受与期望 DATA 位匹配的包，重传不计数。 */
USBFS_FAST_INLINE UINT packet_accepted(const WCH_ENDPOINT *slot, uint8_t status)
{
    if (status & USBFS_UIS_IS_NAK)
        return 0;
    UINT token = status & USBFS_UIS_TOKEN_MASK;
    return slot->in ? token == USBFS_UIS_TOKEN_IN
                    : token == USBFS_UIS_TOKEN_OUT && (status & USBFS_UIS_TOG_OK);
}

/** @brief 对已确认的包翻转 DATA 位。短包或最后的整包结束本次请求，按需追加 IN 零包。 */
static inline UINT account_packet(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    UINT size = slot->in ? slot->last : USBFSD->RX_LEN;
    slot->toggle ^= TOGGLE;
    request->ux_slave_transfer_request_actual_length += size;
    return size < slot->packet_size ||
           (request->ux_slave_transfer_request_actual_length ==
                request->ux_slave_transfer_request_requested_length &&
            !(slot->in && request->ux_slave_transfer_request_force_zlp));
}

/** @brief 只有整笔请求完成才归还缓冲并唤醒调用线程。 */
static inline void complete(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
#ifdef WCH_USBX_H417
    if (slot == &endpoints[1])
        gap_stop();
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
#ifdef WCH_USBFS_ISO_IN
    /* EP3 单包最长 1023 字节，保留与 64 字节传输相同的每字节等待预算。 */
    const UINT limit = 32768u;
#else
    const UINT limit = 2048u;
#endif
    for (UINT i = 0; i < limit; ++i)
    {
        if ((USBFSD->MIS_ST & USBFS_UMS_SIE_FREE) ||
            (USBFSD->INT_FG & (USBFS_UIF_TRANSFER | USBFS_UIF_BUS_RST)))
            return 1;
    }
    /* 锁住所有端点，不能只把当前端点改成 NAK 就交还在途的 DMA 缓冲。
     * 先撤上拉并强制复位 SIE，保持复位直到工作线程已撤销所有 USBX 请求。 */
    resetting = SIE_RECOVERY;
#ifdef WCH_USBX_H417
    gap_stop();
#endif
    NVIC_DisableIRQ(USBFS_IRQn);
    USBFSD->INT_EN = 0;
    USBFSD->UDEV_CTRL = 0;
    USBFSD->BASE_CTRL = USBFS_UC_CLR_ALL | USBFS_UC_RESET_SIE;
    USBFSD->UEP4_1_MOD = 0;
    USBFSD->UEP2_3_MOD = 0;
    dma_fence();
    uint8_t state = USBFSD->BASE_CTRL;
    if ((state & (USBFS_UC_DMA_EN | USBFS_UC_RESET_SIE)) != USBFS_UC_RESET_SIE ||
        USBFSD->UEP4_1_MOD || USBFSD->UEP2_3_MOD)
        wch_panic_detail(WCH_FAULT_USBFS_DMA, state);
    tx_event_flags_set(&events, RESET_EVENT, TX_OR);
    return 0;
}

#ifdef WCH_USBFS_ISO_IN
/** @brief 关中断期间停止等时 IN，结清前一包，防止迟到的空包中断完成新请求。 */
static UINT iso_pause(WCH_ENDPOINT *slot)
{
    UINT number = (UINT)(slot - endpoints);
    if (!wait_for_sie())
        return 0;
    *mode_register(number) &= ~slot->mode;
    dma_fence();
    if (!wait_for_sie())
        return 0;
    if ((USBFSD->INT_FG & USBFS_UIF_TRANSFER) &&
        (USBFSD->INT_ST & (USBFS_UIS_TOKEN_MASK | USBFS_UIS_ENDP_MASK)) ==
            (USBFS_UIS_TOKEN_IN | number))
    {
        if (slot->active)
            slot->active->ux_slave_transfer_request_actual_length = slot->last;
        USBFSD->INT_FG = USBFS_UIF_TRANSFER;
    }
    return 1;
}
#endif

/** @brief 在关中断期间暂停数据端点，结算已 ACK 但尚未进中断的包。
 *  @return 最后一包已经完成本次请求时返回非零。暂停本身不通知线程。
 */
static UINT pause_endpoint(WCH_ENDPOINT *slot)
{
    UX_SLAVE_TRANSFER *request = slot->active;
#ifdef WCH_USBX_H417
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
    *slot->response |= NAK;
    dma_fence();
    if (!wait_for_sie())
        return 0;
    /* 超时与最后一次 ACK 可能重叠。INT_BUSY 在清标志前冻结下一笔事务。
     * 只消费本端点的完成通知，其他端点仍交给 ISR。 */
    if (USBFSD->INT_FG & USBFS_UIF_TRANSFER)
    {
        uint8_t status = USBFSD->INT_ST;
        /* SETUP 始终交给 EP0，不能按共享 ENDP 位误清其完成标志。 */
        if ((status & USBFS_UIS_TOKEN_MASK) != USBFS_UIS_TOKEN_SETUP &&
            (status & USBFS_UIS_ENDP_MASK) == (UINT)(slot - endpoints))
        {
            if (packet_accepted(slot, status))
                finished = account_packet(slot, request);
            USBFSD->INT_FG = USBFS_UIF_TRANSFER;
        }
    }
    *slot->response = slot->toggle |
                      (slot->endpoint->ux_slave_endpoint_state == UX_ENDPOINT_HALTED ? STALL : NAK);
    dma_fence();
    return finished;
}

#ifdef WCH_USBX_H417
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
        (USBFSD->INT_FG & USBFS_UIF_BUS_RST) ||
        slot->endpoint->ux_slave_endpoint_state == UX_ENDPOINT_HALTED ||
        request->ux_slave_transfer_request_status != UX_TRANSFER_STATUS_PENDING)
        return;
    ULONG before = request->ux_slave_transfer_request_actual_length;
    if (!before || before >= request->ux_slave_transfer_request_requested_length)
        return;
    UINT finished = pause_endpoint(slot);
    if (resetting || (USBFSD->INT_FG & USBFS_UIF_BUS_RST) || slot->active != request)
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

/** @brief USBX 自己通知被取消的线程，DCD 不得再释放一次信号量。 */
static void cancel(WCH_ENDPOINT *slot)
{
#ifdef WCH_USBFS_ISO_IN
    if (slot->iso_in)
    {
        if (!resetting)
            (void)iso_pause(slot);
    }
    else
#endif
        (void)pause_endpoint(slot);
    slot->active = UX_NULL;
}

/** @brief 从线程提交同步请求。数据端点阻塞到完成、取消或超时，EP0 由控制线程应答。
 *  @param request 由 USBX 持有的传输对象，数据缓冲按字对齐，OUT 容量按最大包长取整。
 *  @return USBX 完成码。超时也保留已确认的实际长度。
 */
static UINT transfer(UX_SLAVE_TRANSFER *request)
{
    UX_SLAVE_ENDPOINT *ep = request->ux_slave_transfer_request_endpoint;
    WCH_ENDPOINT *slot = ep->ux_slave_endpoint_ed;
    ULONG length = request->ux_slave_transfer_request_requested_length;
    if (!slot)
    {
        request->ux_slave_transfer_request_status = UX_TRANSFER_STATUS_ABORT;
        return UX_TRANSFER_NOT_READY;
    }
    if (slot == endpoints)
    {
        /* 控制请求线程返回后才开放 EP0。USBX 的 DATA_OUT 表示设备发往主机。 */
        if (length > UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH ||
            length > _ux_utility_short_get(request->ux_slave_transfer_request_setup + 6))
            return UX_TRANSFER_BUFFER_OVERFLOW;
        control.remaining = length;
        control.zlp = request->ux_slave_transfer_request_force_zlp;
        return UX_SUCCESS;
    }
    if ((length && !request->ux_slave_transfer_request_data_pointer) ||
#ifdef WCH_USBFS_ISO_IN
        (slot->iso_in && length > slot->packet_size) ||
#endif
        ((uintptr_t)request->ux_slave_transfer_request_data_pointer & 3u) ||
        (!slot->in && (!length || length % slot->packet_size)))
    {
        request->ux_slave_transfer_request_status = UX_TRANSFER_STATUS_ABORT;
        return UX_INVALID_PARAMETER;
    }

    TX_INTERRUPT_SAVE_AREA
    TX_DISABLE
    if (resetting || slot->endpoint != ep || slot->active ||
        request->ux_slave_transfer_request_status != UX_TRANSFER_STATUS_PENDING)
    {
        if (!slot->active)
            request->ux_slave_transfer_request_status = UX_TRANSFER_STATUS_ABORT;
        TX_RESTORE
        return UX_TRANSFER_NOT_READY;
    }
    /* 上一个请求可能在进入 DCD 等待前被 USBX 取消。不能让它的计数
     * 唤醒本次传输并提前把 DMA 缓冲交还调用者。 */
    if (request->ux_slave_transfer_request_semaphore.tx_semaphore_count)
        (void)tx_semaphore_get(&request->ux_slave_transfer_request_semaphore, TX_NO_WAIT);
#ifdef WCH_USBFS_ISO_IN
    if (slot->iso_in)
    {
        if (!iso_pause(slot) || (USBFSD->INT_FG & USBFS_UIF_BUS_RST))
        {
            request->ux_slave_transfer_request_status = UX_TRANSFER_STATUS_ABORT;
            TX_RESTORE
            return UX_TRANSFER_BUS_RESET;
        }
        slot->active = request;
        iso_arm(slot, request);
        *mode_register(slot - endpoints) |= slot->mode;
    }
    else
#endif
    {
        slot->active = request;
        arm_packet(slot, request);
    }
    TX_RESTORE
    if (tx_semaphore_get(&request->ux_slave_transfer_request_semaphore,
                         request->ux_slave_transfer_request_timeout) != TX_SUCCESS)
    {
        TX_DISABLE
        if (slot->active == request)
        {
            cancel(slot);
            request->ux_slave_transfer_request_completion_code =
                resetting ? UX_TRANSFER_BUS_RESET : UX_TRANSFER_TIMEOUT;
            request->ux_slave_transfer_request_status = UX_TRANSFER_STATUS_ABORT;
        }
        else
            (void)tx_semaphore_get(&request->ux_slave_transfer_request_semaphore, TX_NO_WAIT);
        TX_RESTORE
    }
    return request->ux_slave_transfer_request_completion_code;
}

/** @brief 同步处理 USBX 设备栈命令。地址必须等 SET_ADDRESS 状态包发送完才写入。 */
static UINT dispatch(UX_SLAVE_DCD *dcd, UINT command, VOID *arg)
{
    (void)dcd;
    UX_SLAVE_ENDPOINT *ep = arg;
    switch (command)
    {
    case UX_DCD_CREATE_ENDPOINT:
        return create_endpoint(ep);
    case UX_DCD_TRANSFER_REQUEST:
        return transfer(arg);
    case UX_DCD_TRANSFER_ABORT:
        ep = ((UX_SLAVE_TRANSFER *)arg)->ux_slave_transfer_request_endpoint;
        if (ep->ux_slave_endpoint_ed && ((WCH_ENDPOINT *)ep->ux_slave_endpoint_ed)->active == arg)
            cancel(ep->ux_slave_endpoint_ed);
        return UX_SUCCESS;
    case UX_DCD_SET_DEVICE_ADDRESS:
        control.address = (uintptr_t)arg | 0x80;
        return UX_SUCCESS;
    case UX_DCD_CHANGE_STATE:
        /* SET_CONFIGURATION(0) 只撤销配置。已配置事件仍由各类的激活回调发布。 */
        if ((uintptr_t)arg == UX_DEVICE_ATTACHED &&
            _ux_system_slave->ux_system_slave_change_function)
            _ux_system_slave->ux_system_slave_change_function(UX_DEVICE_ATTACHED);
        return (uintptr_t)arg == UX_DEVICE_ATTACHED || (uintptr_t)arg == UX_DEVICE_CONFIGURED
                   ? UX_SUCCESS
                   : UX_FUNCTION_NOT_SUPPORTED;
    case UX_DCD_ENDPOINT_STATUS:
    {
        UINT number = (uintptr_t)arg & 0x7f;
        if (number >= ENDPOINTS || !endpoints[number].endpoint)
            return UX_ERROR;
        return endpoints[number].endpoint->ux_slave_endpoint_state == UX_ENDPOINT_HALTED;
    }
    case UX_DCD_DESTROY_ENDPOINT:
    case UX_DCD_STALL_ENDPOINT:
    case UX_DCD_RESET_ENDPOINT:
    {
        WCH_ENDPOINT *slot = ep->ux_slave_endpoint_ed;
        if (!slot)
            return UX_ENDPOINT_HANDLE_UNKNOWN;
#ifdef WCH_USBFS_ISO_IN
        /* 等时端点没有 HALT 状态，也不使用数据翻转位。 */
        if (slot->iso_in && command != UX_DCD_DESTROY_ENDPOINT)
            return command == UX_DCD_RESET_ENDPOINT ? UX_SUCCESS : UX_FUNCTION_NOT_SUPPORTED;
#endif
        TX_INTERRUPT_SAVE_AREA
        TX_DISABLE
        if (slot == endpoints)
            control.stalled = command == UX_DCD_STALL_ENDPOINT;
        else if (command != UX_DCD_DESTROY_ENDPOINT)
        {
            /* HALT 和清 HALT 都可能碰到已发出 ACK 的事务。先停 DMA 再改
             * PID，防止迟到的中断重新开放 STALL 或令传输错位。 */
            if (pause_endpoint(slot))
                complete(slot, slot->active);
            if (resetting)
            {
                TX_RESTORE
                return UX_TRANSFER_BUS_RESET;
            }
            if (command == UX_DCD_STALL_ENDPOINT)
            {
                ep->ux_slave_endpoint_state = UX_ENDPOINT_HALTED;
                *slot->response = STALL;
            }
            else
            {
                slot->toggle = 0;
                if (slot->active)
                {
                    arm_packet(slot, slot->active);
#ifdef WCH_USBX_H417
                    if (slot->active->ux_slave_transfer_request_actual_length)
                        gap_restart(slot, slot->active);
#endif
                }
                else
                    *slot->response = NAK;
            }
        }
        if (command == UX_DCD_DESTROY_ENDPOINT)
        {
            if (slot != endpoints)
            {
                /* CDC 类撤销时只取消两个批量端点。通知端点若仍有请求，
                 * 也要经 USBX 的取消路径停止 DMA 并唤醒等待线程。 */
                if (slot->active)
                    ux_device_stack_transfer_abort(slot->active, UX_TRANSFER_BUS_RESET);
                *mode_register(slot - endpoints) &= ~slot->mode;
            }
            slot->endpoint = UX_NULL;
            ep->ux_slave_endpoint_ed = UX_NULL;
        }
        TX_RESTORE
        return UX_SUCCESS;
    }
    default:
        return UX_FUNCTION_NOT_SUPPORTED;
    }
}

/** @brief 收到首个 SETUP 后选择全速框架，初始化 USBX 的控制端点。 */
static void attach(void)
{
    UX_SYSTEM_SLAVE *system = _ux_system_slave;
    UX_SLAVE_DEVICE *device = &system->ux_system_slave_device;
    UX_SLAVE_ENDPOINT *ep = &device->ux_slave_device_control_endpoint;
    UX_SLAVE_TRANSFER *request = &ep->ux_slave_endpoint_transfer_request;
    system->ux_system_slave_speed = UX_FULL_SPEED_DEVICE;
    system->ux_system_slave_device_framework = system->ux_system_slave_device_framework_full_speed;
    system->ux_system_slave_device_framework_length =
        system->ux_system_slave_device_framework_length_full_speed;
    _ux_utility_descriptor_parse(
        system->ux_system_slave_device_framework, _ux_system_device_descriptor_structure,
        UX_DEVICE_DESCRIPTOR_ENTRIES, (UCHAR *)&device->ux_slave_device_descriptor);
    ep->ux_slave_endpoint_descriptor.wMaxPacketSize = CONTROL_SIZE;
    ep->ux_slave_endpoint_state = UX_ENDPOINT_RESET;
    request->ux_slave_transfer_request_endpoint = ep;
    request->ux_slave_transfer_request_timeout = UX_MS_TO_TICK(UX_CONTROL_TRANSFER_TIMEOUT);
    (void)create_endpoint(ep);
    device->ux_slave_device_state = UX_DEVICE_ATTACHED;
}

/** @brief EP0 共用 64 字节 DMA 区。载入控制读的下一段或控制写的状态零包。 */
static void control_in(UCHAR toggle)
{
    UX_SLAVE_TRANSFER *request = &endpoints[0].endpoint->ux_slave_endpoint_transfer_request;
    UINT length = control.remaining > CONTROL_SIZE ? CONTROL_SIZE : control.remaining;
    if (length)
        memcpy(ep0, request->ux_slave_transfer_request_data_pointer + control.offset, length);
    else
        control.zlp = 0;
    control.offset += length;
    control.remaining -= length;
    USBFSD->UEP0_TX_LEN = length;
    dma_fence();
    USBFSD->UEP0_TX_CTRL = toggle;
}

/** @brief 处理标准接口请求。只重置被重新选择的接口，不影响同一配置的其他接口。 */
static UINT interface_request(UX_SLAVE_TRANSFER *request, UINT index, UINT value, UINT length)
{
    UX_SLAVE_DEVICE *device = &_ux_system_slave->ux_system_slave_device;
    UX_SLAVE_INTERFACE *itf = device->ux_slave_device_first_interface;
    while (itf && itf->ux_slave_interface_descriptor.bInterfaceNumber != index)
        itf = itf->ux_slave_interface_next_interface;
    if (!itf || device->ux_slave_device_state != UX_DEVICE_CONFIGURED)
        return UX_INTERFACE_HANDLE_UNKNOWN;
    if (request->ux_slave_transfer_request_setup[1] == UX_GET_STATUS)
    {
        /* USB 2.0 §9.4.5，已配置接口的两个状态字节均为零。 */
        if (value || length != 2)
            return UX_INVALID_PARAMETER;
        memset(request->ux_slave_transfer_request_data_pointer, 0, 2);
        request->ux_slave_transfer_request_phase = UX_TRANSFER_PHASE_DATA_OUT;
        return ux_device_stack_transfer_request(request, 2, 2);
    }
    if (length)
        return UX_INVALID_PARAMETER;
    if (value != itf->ux_slave_interface_descriptor.bAlternateSetting)
        return _ux_device_stack_control_request_process(request);
    /* USBX 同值时直接返回。先通知等待的调用者，再清除 HALT 并从 DATA0 开始。 */
    for (UX_SLAVE_ENDPOINT *ep = itf->ux_slave_interface_first_endpoint; ep;
         ep = ep->ux_slave_endpoint_next_endpoint)
    {
#ifdef WCH_USBFS_ISO_IN
        /* 重复选择同一个 Alt 不会重新触发类的 change 回调，保留正在运行的流。 */
        if ((ep->ux_slave_endpoint_descriptor.bmAttributes & UX_MASK_ENDPOINT_TYPE) ==
            UX_ISOCHRONOUS_ENDPOINT)
            continue;
#endif
        ux_device_stack_transfer_abort(&ep->ux_slave_endpoint_transfer_request,
                                       UX_TRANSFER_BUS_RESET);
        if (resetting || dispatch(&_ux_system_slave->ux_system_slave_dcd, UX_DCD_RESET_ENDPOINT,
                                  ep) != UX_SUCCESS)
            return UX_TRANSFER_ERROR;
        ep->ux_slave_endpoint_state = UX_ENDPOINT_RESET;
    }
    return UX_SUCCESS;
}

/** @brief 补齐 USBX v6.5.2 标准请求的边界行为。类请求和厂商请求仍由 USBX 处理。 */
static UINT standard_request(UX_SLAVE_TRANSFER *request)
{
    UX_SYSTEM_SLAVE *system = _ux_system_slave;
    UCHAR *setup = request->ux_slave_transfer_request_setup;
    UINT type = setup[0], command = setup[1];
    UINT value = _ux_utility_short_get(setup + 2);
    UINT index = _ux_utility_short_get(setup + 4);
    UINT length = _ux_utility_short_get(setup + 6);
    if ((type == UX_REQUEST_TARGET_INTERFACE && command == UX_SET_INTERFACE) ||
        (type == (UX_REQUEST_IN | UX_REQUEST_TARGET_INTERFACE) && command == UX_GET_STATUS))
        return interface_request(request, index, value, length);
    if (type == (UX_REQUEST_IN | UX_REQUEST_TARGET_ENDPOINT) && command == UX_GET_STATUS)
    {
        /* 上游按端点号查询前先核对完整地址。只有 EP0 可共用两个方向。 */
        UINT number = index & ~DIRECTION;
        if (value || length != 2 || number >= ENDPOINTS || !endpoints[number].endpoint ||
            (number && endpoints[number].in != (index & DIRECTION)))
            return UX_INVALID_PARAMETER;
    }
    if (type == UX_REQUEST_TARGET_DEVICE && command == UX_SET_CONFIGURATION && value &&
        value == system->ux_system_slave_device.ux_slave_device_configuration_selected)
    {
        /* USB 2.0 §9.4.5，同值配置也要复位全部端点。让 USBX 撤销类和旧请求后重建。 */
        if (index || length || ux_device_stack_configuration_set(0) != UX_SUCCESS || resetting)
            return UX_TRANSFER_ERROR;
    }
    /* USBFS 只支持全速。上游收到类型 7 时总会尝试发送全速配置。 */
    if (type == UX_REQUEST_IN && command == UX_GET_DESCRIPTOR &&
        ((value >> 8) == UX_OTHER_SPEED_DESCRIPTOR_ITEM ||
         (value >> 8) == UX_DEVICE_QUALIFIER_DESCRIPTOR_ITEM))
        return UX_FUNCTION_NOT_SUPPORTED;
    return _ux_device_stack_control_request_process(request);
}

/** @brief 协议栈分派 SETUP 时允许中断，新复位或新 SETUP 到达后放弃旧响应。 */
static void process_setup(void)
{
    UX_SLAVE_DEVICE *device = &_ux_system_slave->ux_system_slave_device;
    UX_SLAVE_ENDPOINT *ep = &device->ux_slave_device_control_endpoint;
    UX_SLAVE_TRANSFER *request = &ep->ux_slave_endpoint_transfer_request;
    TX_INTERRUPT_SAVE_AREA
    TX_DISABLE
    if (!control.ready || resetting)
    {
        TX_RESTORE
        return;
    }
    control.ready = 0;
    ULONG setup = setup_count;
    memcpy(request->ux_slave_transfer_request_setup, control.setup, sizeof(control.setup));
    if (control.received)
        memcpy(request->ux_slave_transfer_request_data_pointer, control.data, control.received);
    request->ux_slave_transfer_request_actual_length = control.received;
    TX_RESTORE

    if (device->ux_slave_device_state == UX_DEVICE_RESET)
        attach();
    control.offset = control.remaining = control.stalled = control.address = control.zlp = 0;
    ep->ux_slave_endpoint_state = UX_ENDPOINT_RESET;
    request->ux_slave_transfer_request_completion_code = UX_SUCCESS;
    request->ux_slave_transfer_request_phase = UX_TRANSFER_PHASE_SETUP;
    UINT status = standard_request(request);
    TX_DISABLE
    uint8_t flags = USBFSD->INT_FG;
    if (!resetting && setup == setup_count && !(flags & USBFS_UIF_BUS_RST) &&
        !((flags & USBFS_UIF_TRANSFER) &&
          (USBFSD->INT_ST & USBFS_UIS_TOKEN_MASK) == USBFS_UIS_TOKEN_SETUP))
    {
        if (status != UX_SUCCESS || control.stalled)
        {
            USBFSD->UEP0_TX_CTRL = STALL;
            USBFSD->UEP0_RX_CTRL = STALL;
        }
        else
            control_in(TOGGLE);
    }
    TX_RESTORE
}

/** @brief 复位时让 USBX 先撤销旧类实例、终止请求，再接收新配置。 */
static void worker(ULONG input)
{
    (void)input;
    UINT suspended = 0;
    for (;;)
    {
        ULONG pending;
        tx_event_flags_get(&events, RESET_EVENT | SETUP_EVENT | POWER_EVENT, TX_OR_CLEAR, &pending,
                           TX_WAIT_FOREVER);
        if (pending & RESET_EVENT)
        {
            suspended = 0;
            ULONG epoch = bus_resets;
            if (_ux_system_slave->ux_system_slave_device.ux_slave_device_state != UX_DEVICE_RESET)
                ux_device_stack_disconnect();
            if (resetting == SIE_RECOVERY)
            {
                /* 让主机识别断开，等待期间允许其他线程运行。丢弃旧的 SETUP。 */
                tx_thread_sleep(UX_MS_TO_TICK(600));
                connect_device();
                continue;
            }
            TX_INTERRUPT_SAVE_AREA
            TX_DISABLE
            if (epoch == bus_resets)
                resetting = 0;
            TX_RESTORE
        }
        if (pending & SETUP_EVENT)
            process_setup();
        /* 在线程内按最新总线状态通知应用，复位时丢弃上一连接的挂起事件。 */
        if ((pending & (POWER_EVENT | RESET_EVENT)) == POWER_EVENT && !resetting &&
            _ux_system_slave->ux_system_slave_device.ux_slave_device_state == UX_DEVICE_CONFIGURED)
        {
            UINT now = !!(USBFSD->MIS_ST & USBFS_UMS_SUSPEND);
            if (now != suspended && _ux_system_slave->ux_system_slave_change_function)
                _ux_system_slave->ux_system_slave_change_function(now ? UX_DEVICE_SUSPENDED
                                                                      : UX_DEVICE_RESUMED);
            suspended = now;
        }
    }
}

#ifdef WCH_USBFS_FAST_IRQ
/** @brief 纯 M 态下只续传连续的批量整包。短包、末包、复位和其他事件走完整入口。
 *  @details 入口已关中断，仅使用整数。清 TRANSFER 前 INT_BUSY 冻结事务，确认后
 *           先发布下一包 DMA 地址和 DATA 位，再解除冻结。此处不能调用内核服务。
 *  @return 已经确认并续传时返回 1。返回 0 时未修改请求和硬件。
 */
__attribute__((noinline)) UINT wch_usbfs_try_advance(void)
{
    uint8_t flags = USBFSD->INT_FG;
    /* 设备模式的 HST_SOF 不是中断源。其余设备异常事件留给常规入口。 */
    const uint8_t sources =
        USBFS_UIF_FIFO_OV | USBFS_UIF_SUSPEND | USBFS_UIF_TRANSFER | USBFS_UIF_BUS_RST;
    if ((flags & sources) != USBFS_UIF_TRANSFER || resetting)
        return 0;
    uint8_t status = USBFSD->INT_ST;
    UINT number = status & USBFS_UIS_ENDP_MASK;
    if (number != 1 && number != 2)
        return 0;
    WCH_ENDPOINT *slot = &endpoints[number];
    UX_SLAVE_TRANSFER *request = slot->active;
    if (!request || slot->in != (number == 2 ? DIRECTION : 0) || slot->packet_size != 64 ||
        !packet_accepted(slot, status) || (slot->in ? slot->last : USBFSD->RX_LEN) != 64 ||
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
    *slot->response = slot->toggle;
    USBFSD->INT_FG = USBFS_UIF_TRANSFER;
    gap_restart(slot, request);
    return 1;
}
#endif

/** @brief 完成一个数据事务。只在整个传输结束时通知 USBX。 */
static inline void data_done(UINT number, uint8_t status)
{
    WCH_ENDPOINT *slot = &endpoints[number];
    UX_SLAVE_TRANSFER *request = slot->active;
#ifdef WCH_USBFS_ISO_IN
    if (slot->iso_in)
    {
        /* 每笔请求仅占一个服务周期。INT_BUSY 解除前切回空包，避免空闲时重复读 DMA。 */
        if (request && (status & USBFS_UIS_TOKEN_MASK) == USBFS_UIS_TOKEN_IN)
        {
            request->ux_slave_transfer_request_actual_length = slot->last;
            iso_arm(slot, UX_NULL);
            USBFSD->INT_FG = USBFS_UIF_TRANSFER;
            complete(slot, request);
        }
        else
            USBFSD->INT_FG = USBFS_UIF_TRANSFER;
        return;
    }
#endif
    if (request && packet_accepted(slot, status))
    {
        if (!account_packet(slot, request))
        {
            arm_packet(slot, request);
#ifdef WCH_USBX_H417
            USBFSD->INT_FG = USBFS_UIF_TRANSFER;
            gap_restart(slot, request);
            return;
#endif
        }
        else
        {
            *slot->response = slot->toggle | NAK;
            USBFSD->INT_FG = USBFS_UIF_TRANSFER;
            complete(slot, request);
            return;
        }
    }
    /* INT_BUSY 在此之前禁止再收到同一端点的下一包。 */
    USBFSD->INT_FG = USBFS_UIF_TRANSFER;
}

/** @brief 接收控制写数据，校验完整长度后再把请求交给 USBX。 */
static void control_out(void)
{
    UINT length = USBFSD->RX_LEN;
    UINT total = control.setup[6] | (control.setup[7] << 8);
    if (control.setup[0] & DIRECTION)
    {
        USBFSD->UEP0_RX_CTRL = length ? STALL : NAK;
        return;
    }
    if (length > CONTROL_SIZE || total > sizeof(control.data) ||
        control.received + length > total ||
        (length < CONTROL_SIZE && control.received + length != total))
    {
        USBFSD->UEP0_RX_CTRL = STALL;
        USBFSD->UEP0_TX_CTRL = STALL;
        return;
    }
    dma_fence();
    memcpy(control.data + control.received, ep0, length);
    control.received += length;
    if (control.received < total)
        USBFSD->UEP0_RX_CTRL ^= TOGGLE;
    else
    {
        USBFSD->UEP0_RX_CTRL = NAK;
        control.ready = 1;
        tx_event_flags_set(&events, SETUP_EVENT, TX_OR);
    }
}

/** @brief 总线复位后仅开放 EP0。其余端点由 SET_CONFIGURATION 按描述符建立。 */
static void reset_device(void)
{
#ifdef WCH_USBX_H417
    gap_stop();
#endif
    USBFSD->DEV_ADDR = 0;
    USBFSD->UEP4_1_MOD = 0;
    USBFSD->UEP2_3_MOD = 0;
    USBFSD->UEP5_6_MOD = 0;
    USBFSD->UEP7_MOD = 0;
    USBFSD->UEP0_DMA = (uintptr_t)ep0;
    USBFSD->UEP0_TX_LEN = 0;
    USBFSD->UEP0_TX_CTRL = NAK;
    USBFSD->UEP0_RX_CTRL = USBFS_UEP_R_RES_ACK;
    control.received = control.remaining = control.offset = control.zlp = control.address = 0;
    control.ready = 0;
}

/** @brief 新 SETUP 终止之前的 EP0 请求，等控制写收齐后才唤醒 USBX 线程。 */
static void setup_received(void)
{
    ++setup_count;
    USBFSD->UEP0_TX_CTRL = TOGGLE | NAK;
    USBFSD->UEP0_RX_CTRL = TOGGLE | NAK;
    dma_fence();
    control.ready = control.received = 0;
    /* USBFS 的 SETUP 固定写入 EP0 的 8 字节。和 EVT 一样按令牌分派，
     * 此时共享的 ENDP、RX_LEN 不作为数据端点编号和负载长度使用。 */
    memcpy(control.setup, ep0, sizeof(control.setup));
    UINT length = control.setup[6] | (control.setup[7] << 8);
    if (!(control.setup[0] & DIRECTION) && length)
    {
        if (length > sizeof(control.data))
        {
            USBFSD->UEP0_TX_CTRL = STALL;
            USBFSD->UEP0_RX_CTRL = STALL;
        }
        else
            USBFSD->UEP0_RX_CTRL = TOGGLE;
    }
    else
    {
        control.ready = 1;
        tx_event_flags_set(&events, SETUP_EVENT, TX_OR);
    }
}

/** @brief 控制传输、总线复位和挂起不占用批量传输的中断入口。 */
static __attribute__((noinline)) void control_irq(uint8_t flags, uint8_t status)
{
    if (flags & USBFS_UIF_BUS_RST)
    {
        resetting = BUS_RESET;
        ++bus_resets;
        reset_device();
        USBFSD->INT_FG = flags;
        tx_event_flags_set(&events, RESET_EVENT, TX_OR);
    }
    else if (flags & USBFS_UIF_TRANSFER)
    {
        /* USBFS 的 SETUP 是 TRANSFER 中断的一个令牌，和 IN/OUT 共用清除位。 */
        if ((status & USBFS_UIS_TOKEN_MASK) == USBFS_UIS_TOKEN_SETUP)
            setup_received();
        else if (!(status & USBFS_UIS_ENDP_MASK))
        {
            switch (status & USBFS_UIS_TOKEN_MASK)
            {
            case USBFS_UIS_TOKEN_IN:
                if (control.remaining || control.zlp)
                    control_in((USBFSD->UEP0_TX_CTRL ^ TOGGLE) & TOGGLE);
                else
                {
                    USBFSD->UEP0_TX_CTRL = NAK;
                    if (control.setup[0] & DIRECTION)
                        USBFSD->UEP0_RX_CTRL = TOGGLE;
                    else if (control.address)
                    {
                        USBFSD->DEV_ADDR = control.address & 0x7f;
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
        USBFSD->INT_FG = USBFS_UIF_TRANSFER;
    }
    else
    {
        USBFSD->INT_FG = flags;
        if (flags & USBFS_UIF_SUSPEND)
            tx_event_flags_set(&events, POWER_EVENT, TX_OR);
    }
}

void wch_usbfs_isr(void)
{
    uint8_t flags = USBFSD->INT_FG;
    uint8_t status = USBFSD->INT_ST;
    UINT number = status & USBFS_UIS_ENDP_MASK;
    if ((flags & (USBFS_UIF_BUS_RST | USBFS_UIF_TRANSFER)) == USBFS_UIF_TRANSFER && number &&
        number < ENDPOINTS && (status & USBFS_UIS_TOKEN_MASK) != USBFS_UIS_TOKEN_SETUP)
        data_done(number, status);
    else
        control_irq(flags, status);
}

/** @brief 在控制器保持复位且 USBFS 中断已禁用时，重新准备 PHY 和 EP0。 */
static void connect_device(void)
{
    USBFSD->BASE_CTRL = 0;
    USBFSD->BASE_CTRL = USBFS_UC_DMA_EN | USBFS_UC_INT_BUSY;
    reset_device();
    dma_fence();
    USBFSD->INT_FG = 0xff;
    USBFSD->INT_EN = USBFS_UIE_TRANSFER | USBFS_UIE_BUS_RST | USBFS_UIE_SUSPEND;
    resetting = 0;
    NVIC_ClearPendingIRQ(USBFS_IRQn);
    NVIC_EnableIRQ(USBFS_IRQn);
    USBFSD->BASE_CTRL |= USBFS_UC_DEV_PU_EN;
    USBFSD->UDEV_CTRL = USBFS_UD_PD_DIS | USBFS_UD_PORT_EN;
}

UINT wch_usbfs_start(void)
{
    UX_SLAVE_DCD *dcd = &_ux_system_slave->ux_system_slave_dcd;
    if (tx_event_flags_create(&events, "USBFS") != TX_SUCCESS)
        return UX_EVENT_ERROR;
    if (tx_thread_create(&controller, "USBFS control", worker, 0, worker_stack,
                         sizeof(worker_stack), 3, 3, TX_NO_TIME_SLICE, TX_AUTO_START) != TX_SUCCESS)
        return UX_THREAD_ERROR;
    dcd->ux_slave_dcd_function = dispatch;
    dcd->ux_slave_dcd_controller_hardware = endpoints;
    dcd->ux_slave_dcd_status = UX_DCD_STATUS_OPERATIONAL;
    wch_usbfs_clock_init();
#ifdef WCH_USBX_H417
    wch_usbfs_gap_init();
#endif
    USBFSD->BASE_CTRL = USBFS_UC_CLR_ALL | USBFS_UC_RESET_SIE;
    /* 超过原厂要求的 10 us，不占用 ThreadX 的 SysTick。 */
    tx_thread_sleep(2);
    connect_device();
    return UX_SUCCESS;
}
#endif /* WCH_USBX_FS */
