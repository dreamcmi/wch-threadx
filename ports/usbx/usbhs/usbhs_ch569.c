/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs_ch569.c
 * @brief CH565W、CH569W 的 USBHS 设备控制传输与单事务等时收发。
 * @details CH569DS1 第 13 章。非零端点在控制字节内选择无应答模式，DMA 只访问 RAMX。
 */
#ifdef WCH_USBX_CH569
#include "wch_usbhs.h"
#include "ux_device_stack.h"
#include "ux_system.h"
#include "ux_utility.h"
#include "wch_fault.h"
#include "CH56x_common.h"
#include <string.h>

#if !defined(WCH_USBX_ISO) || defined(UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT)
#error "CH56x USBHS requires single-direction ISO endpoints"
#endif

enum
{
    ENDPOINTS = UX_MAX_DEVICE_ENDPOINTS + 1,
    TOGGLE = RB_UEP_T_TOG_1,
    ACK = UEP_T_RES_ACK,
    NAK = UEP_T_RES_NAK,
    STALL = UEP_T_RES_STALL,
    ISO_MAX = UX_SLAVE_REQUEST_DATA_MAX_LENGTH < 1024 ? UX_SLAVE_REQUEST_DATA_MAX_LENGTH : 1024,
    ISO_STRIDE = (ISO_MAX + 15u) & ~15u
};

_Static_assert(ENDPOINTS >= 2 && ENDPOINTS <= 8, "CH56x USBHS uses physical EP1..7");
_Static_assert(TOGGLE == RB_UEP_R_TOG_1 && ACK == UEP_R_RES_ACK && NAK == UEP_R_RES_NAK &&
                   STALL == UEP_R_RES_STALL,
               "CH56x EP0 response bits must match");

typedef struct
{
    UX_SLAVE_ENDPOINT *endpoint;
    UX_SLAVE_TRANSFER *active;
    volatile uint8_t *mode;
    volatile uint16_t *length;
    UCHAR *buffer;
    uint16_t packet_size;
    uint8_t enable;
    uint8_t in;
    uint8_t iso;
} WCH_ENDPOINT;

static WCH_ENDPOINT endpoints[ENDPOINTS];
#include "../dcd_state.h"

/* DMA 只认 RAMX 的低 17 位地址，且最低 4 位固定为 0。每个物理端点独占一行，
 * 应用仍可使用普通 RAM 中的缓冲。NOLOAD 区域收包前不读，发包前只写实际长度。 */
static _Alignas(16) UCHAR packets[ENDPOINTS - 1][ISO_STRIDE] WCH_USBHS_DMA;
_Static_assert(__alignof__(ep0) >= 16, "CH56x requires 16-byte aligned EP0 DMA");

static inline UINT high_speed_active(void)
{
    return (R8_USB_SPD_TYPE & RB_USBSPEED_MASK) == UST_HS;
}

static inline UINT bus_reset_pending(void)
{
    return R8_USB_INT_FG & RB_USB_IF_BUSRST;
}

static inline UINT bus_suspended(void)
{
    return !!(R8_USB_MIS_ST & RB_USBBUS_SUSPEND);
}

/** @brief 关中断且端点已停时发布一个等时包。无请求时 IN 发空包，OUT 不开放。 */
static inline void iso_begin(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    slot->active = request;
    if (slot->in)
    {
        UINT size = request ? request->ux_slave_transfer_request_requested_length : 0;
        if (size)
            memcpy(slot->buffer, request->ux_slave_transfer_request_data_pointer, size);
        *slot->length = size;
    }
    else if (!request)
        return;
    /* 给 SIE 开放端点前，必须先让 DMA 看见全部载荷和长度。 */
    dma_fence();
    *slot->mode |= slot->enable;
}

/** @brief 普通物理端点只选一个方向，避免收发共用同一行 RAMX。 */
static UINT create_endpoint(UX_SLAVE_ENDPOINT *ep)
{
    static const struct
    {
        volatile uint8_t *mode;
        uint8_t tx, rx;
    } modes[] = {
        {&R8_UEP4_1_MOD, RB_UEP1_TX_EN, RB_UEP1_RX_EN},
        {&R8_UEP2_3_MOD, RB_UEP2_TX_EN, RB_UEP2_RX_EN},
        {&R8_UEP2_3_MOD, RB_UEP3_TX_EN, RB_UEP3_RX_EN},
        {&R8_UEP4_1_MOD, RB_UEP4_TX_EN, RB_UEP4_RX_EN},
        {&R8_UEP5_6_MOD, RB_UEP5_TX_EN, RB_UEP5_RX_EN},
        {&R8_UEP5_6_MOD, RB_UEP6_TX_EN, RB_UEP6_RX_EN},
        {&R8_UEP7_MOD, RB_UEP7_TX_EN, RB_UEP7_RX_EN},
    };
    const UX_ENDPOINT_DESCRIPTOR *desc = &ep->ux_slave_endpoint_descriptor;
    UINT number = desc->bEndpointAddress & 0x7f;
    UINT type = desc->bmAttributes & UX_MASK_ENDPOINT_TYPE;
    if (number >= ENDPOINTS || endpoints[number].endpoint)
        return UX_FUNCTION_NOT_SUPPORTED;
    if (number)
    {
        if (type != UX_ISOCHRONOUS_ENDPOINT ||
            !iso_descriptor_valid(ep, high_speed_active() ? 1024u : 1023u))
            return UX_FUNCTION_NOT_SUPPORTED;
    }
    else if (type != UX_CONTROL_ENDPOINT || desc->wMaxPacketSize != CONTROL_SIZE)
        return UX_FUNCTION_NOT_SUPPORTED;

    WCH_ENDPOINT *slot = &endpoints[number];
    slot->endpoint = ep;
    slot->in = desc->bEndpointAddress & DIRECTION;
    slot->packet_size = desc->wMaxPacketSize;
    slot->iso = number != 0;
    ep->ux_slave_endpoint_ed = slot;
    if (!number)
        return UX_SUCCESS;

    slot->mode = modes[number - 1].mode;
    slot->enable = slot->in ? modes[number - 1].tx : modes[number - 1].rx;
    slot->buffer = packets[number - 1];
    /* EP1～7 的 DMA、包长和控制寄存器分别连续，每一组步长均为 4 字节。 */
    uintptr_t offset = number * 4u;
    slot->length = (volatile uint16_t *)((uintptr_t)&R16_UEP0_T_LEN + offset);
    uintptr_t dma = slot->in ? (uintptr_t)&R32_UEP1_TX_DMA : (uintptr_t)&R32_UEP1_RX_DMA;
    TX_INTERRUPT_SAVE_AREA
    TX_DISABLE
    if (!resetting && !bus_reset_pending())
    {
        *(volatile uint32_t *)(dma + offset - 4) = (uintptr_t)slot->buffer;
        *(volatile uint16_t *)((uintptr_t)&R16_UEP0_MAX_LEN + offset) = slot->packet_size;
        /* 无响应模式忽略握手控制，不得用 NAK 暂停，也不允许自动翻转。 */
        if (slot->in)
            *(volatile uint8_t *)((uintptr_t)&R8_UEP0_TX_CTRL + offset) = RB_UEP_TRES_NO;
        else
            *(volatile uint8_t *)((uintptr_t)&R8_UEP0_RX_CTRL + offset) = RB_UEP_RRES_NO;
        iso_begin(slot, UX_NULL);
    }
    TX_RESTORE
    return UX_SUCCESS;
}

/** @brief 等事务结束或由 INT_BUSY 冻结传输。卡死时先复位 SIE，再交控制线程恢复。 */
static UINT wait_for_sie(void)
{
    for (UINT i = 0; i < 65536u; ++i)
    {
        if ((R8_USB_MIS_ST & RB_USB_SIE_FREE) ||
            (R8_USB_INT_FG & (RB_USB_IF_TRANSFER | RB_USB_IF_BUSRST)))
            return 1;
    }
    resetting = SIE_RECOVERY;
    PFIC_DisableIRQ(USBHS_IRQn);
    R8_USB_INT_EN = 0;
    R8_USB_CTRL = RB_USB_RESET_SIE | RB_USB_CLR_ALL;
    R32_USB_BUF_MODE = 0;
    dma_fence();
    if ((R8_USB_CTRL & (RB_USB_RESET_SIE | RB_USB_DMA_EN)) != RB_USB_RESET_SIE)
        wch_panic_detail(WCH_FAULT_USBHS_DMA, R8_USB_CTRL);
    tx_event_flags_set(&events, RESET_EVENT, TX_OR);
    return 0;
}

/** @brief 同步传输不检查 DATA0/1 匹配位。仅接收本方向、非 NAK 的完成通知。 */
static inline UINT iso_matches(WCH_ENDPOINT *slot, uint8_t status)
{
    UINT token = slot->in ? UIS_TOKEN_IN : UIS_TOKEN_OUT;
    return (status & (RB_USB_ST_NAK | RB_DEV_TOKEN_MASK | RB_DEV_ENDP_MASK)) ==
           (token | (UINT)(slot - endpoints));
}

/** @brief TRANSFER 冻结期间读取共享 RX_LEN，归还应用缓冲前复制有效载荷。 */
static UINT iso_result(WCH_ENDPOINT *slot, UX_SLAVE_TRANSFER *request)
{
    UINT size = slot->in ? *slot->length : R16_USB_RX_LEN;
    if (size > request->ux_slave_transfer_request_requested_length)
    {
        request->ux_slave_transfer_request_actual_length = 0;
        return UX_TRANSFER_BUFFER_OVERFLOW;
    }
    if (!slot->in && size)
    {
        dma_fence();
        memcpy(request->ux_slave_transfer_request_data_pointer, slot->buffer, size);
    }
    request->ux_slave_transfer_request_actual_length = size;
    return UX_SUCCESS;
}

/** @brief 关中断期间停止本方向。清除旧包的完成标志，不吞掉其他端点的事务。 */
static UINT iso_pause(WCH_ENDPOINT *slot)
{
    if (!wait_for_sie())
        return 0;
    *slot->mode &= ~slot->enable;
    dma_fence();
    if (!wait_for_sie())
        return 0;
    if ((R8_USB_INT_FG & (RB_USB_IF_TRANSFER | RB_USB_IF_BUSRST)) == RB_USB_IF_TRANSFER &&
        iso_matches(slot, R8_USB_INT_ST))
    {
        if (slot->active)
            (void)iso_result(slot, slot->active);
        R8_USB_INT_FG = RB_USB_IF_TRANSFER | RB_USB_IF_ISOACT;
    }
    return 1;
}

static inline void disable_endpoint(WCH_ENDPOINT *slot)
{
    if (!resetting)
        (void)iso_pause(slot);
}

static inline UINT control_response_valid(ULONG setup)
{
    return !resetting && setup == setup_count &&
           !(R8_USB_INT_FG & (RB_USB_IF_BUSRST | RB_USB_IF_SETUOACT));
}

static inline void ep0_tx(uint8_t state)
{
    R8_UEP0_TX_CTRL = state;
}

static inline void ep0_rx(uint8_t state)
{
    R8_UEP0_RX_CTRL = state;
}

static inline UINT ep0_rx_length(void)
{
    return R16_USB_RX_LEN;
}

static inline void ep0_next_out(void)
{
    ep0_rx((R8_UEP0_RX_CTRL ^ TOGGLE) & TOGGLE);
}

static inline void ep0_send(UINT length, uint8_t toggle)
{
    R16_UEP0_T_LEN = length;
    dma_fence();
    ep0_tx(toggle | ACK);
}

#define HS_FRAME_NUMBER() (R16_USB_FRAME_NO & 0x7ffu)
#include "../dcd_transfer.h"
#include "../dcd_control.h"

/** @brief 总线复位时撤下所有数据端点。只有 EP0 共用一块收发缓冲。 */
static void reset_device(void)
{
    R32_USB_BUF_MODE = 0;
    R8_USB_DEV_AD = 0;
    R32_UEP0_RT_DMA = (uintptr_t)ep0;
    R16_UEP0_MAX_LEN = sizeof(ep0);
    R16_UEP0_T_LEN = 0;
    ep0_tx(NAK);
    ep0_rx(ACK);
    control.ready = control.received = control.remaining = control.zlp = control.address = 0;
}

/** @brief 仅在控制写的 IN 状态包完成后设置新地址。 */
static void ep0_done(uint8_t status)
{
    if (status & RB_USB_ST_NAK)
        return;
    if ((status & RB_DEV_TOKEN_MASK) == UIS_TOKEN_IN)
    {
        if (control.remaining || control.zlp)
            control_in((R8_UEP0_TX_CTRL ^ TOGGLE) & TOGGLE);
        else
        {
            ep0_tx(NAK);
            if (control.setup[0] & DIRECTION)
                ep0_rx(TOGGLE | ACK);
            else if (control.address)
            {
                R8_USB_DEV_AD = control.address & 0x7fu;
                control.address = 0;
            }
        }
    }
    else if ((status & RB_DEV_TOKEN_MASK) == UIS_TOKEN_OUT && (status & RB_USB_ST_TOGOK))
        control_out();
}

/** @brief 每次完成一个服务间隔。无应用请求的 IN 空包不产生 USBX 完成通知。 */
static void iso_done(WCH_ENDPOINT *slot, uint8_t status)
{
    UX_SLAVE_TRANSFER *request = slot->active;
    if (!slot->endpoint || !request || resetting || !iso_matches(slot, status))
        return;
    *slot->mode &= ~slot->enable;
    dma_fence();
    UINT result = iso_result(slot, request);
    iso_begin(slot, UX_NULL);
    request->ux_slave_transfer_request_completion_code = result;
    request->ux_slave_transfer_request_status =
        result == UX_SUCCESS ? UX_TRANSFER_STATUS_COMPLETED : UX_TRANSFER_STATUS_ABORT;
    tx_semaphore_put(&request->ux_slave_transfer_request_semaphore);
}

void wch_usbhs_isr(void)
{
    uint8_t flags = R8_USB_INT_FG;
    if (flags & RB_USB_IF_BUSRST)
    {
        resetting = BUS_RESET;
        ++bus_resets;
        reset_device();
        R8_USB_INT_FG = flags;
        tx_event_flags_set(&events, RESET_EVENT, TX_OR);
    }
    else if (flags & RB_USB_IF_TRANSFER)
    {
        uint8_t status = R8_USB_INT_ST;
        UINT number = status & RB_DEV_ENDP_MASK;
        /* 新 SETUP 已占用 EP0 DMA 时，旧 IN 不能再写下一包覆盖它。
         * 此处只清 TRANSFER，保留 SETUP 标志交给下一次中断。 */
        if (!number && !(flags & RB_USB_IF_SETUOACT))
            ep0_done(status);
        else if (number && number < ENDPOINTS)
            iso_done(&endpoints[number], status);
        /* ISOACT 只表示令牌到达。长度和 DMA 数据都在 TRANSFER 时结算。 */
        R8_USB_INT_FG = RB_USB_IF_TRANSFER | RB_USB_IF_ISOACT;
    }
    else if (flags & RB_USB_IF_SETUOACT)
    {
        ++setup_count;
        ep0_tx(TOGGLE | NAK);
        ep0_rx(TOGGLE | NAK);
        dma_fence();
        memcpy(control.setup, ep0, sizeof(control.setup));
        control.ready = control.received = 0;
        setup_data_stage();
        R8_USB_INT_FG = RB_USB_IF_SETUOACT;
    }
    else
    {
        R8_USB_INT_FG = flags;
        if (flags & RB_USB_IF_SUSPEND)
            tx_event_flags_set(&events, POWER_EVENT, TX_OR);
    }
}

/** @brief PHY 已供时钟。只启动 USB2.0 设备，准备好 EP0 后再开放上拉和中断。 */
static void connect_device(void)
{
    R8_USB_CTRL = UCST_HS | RB_USB_INT_BUSY | RB_USB_DMA_EN;
    reset_device();
    R8_USB_INT_FG = 0xff;
    R8_USB_INT_EN = RB_USB_IE_SETUPACT | RB_USB_IE_TRANS | RB_USB_IE_SUSPEND | RB_USB_IE_BUSRST;
    resetting = 0;
    PFIC_ClearPendingIRQ(USBHS_IRQn);
    dma_fence();
    R8_USB_CTRL |= RB_DEV_PU_EN;
    PFIC_EnableIRQ(USBHS_IRQn);
}

UINT wch_usbhs_start(void)
{
    /* 所有 USER_MEM 配置都具备前 32 KiB RAMX，地址不符时禁止让硬件截断地址。 */
    if ((uintptr_t)ep0 < (uintptr_t)BA_RAMX ||
        (uintptr_t)ep0 + sizeof(ep0) > (uintptr_t)BA_RAMX + 32768u ||
        (uintptr_t)packets < (uintptr_t)BA_RAMX ||
        (uintptr_t)packets + sizeof(packets) > (uintptr_t)BA_RAMX + 32768u)
        return UX_INVALID_PARAMETER;
    UINT status = register_dcd("USBHS", "USB control");
    if (status != UX_SUCCESS)
        return status;
    wch_usbhs_clock_init();
    R8_USB_CTRL = RB_USB_RESET_SIE | RB_USB_CLR_ALL;
    tx_thread_sleep(2);
    connect_device();
    return UX_SUCCESS;
}
#endif
