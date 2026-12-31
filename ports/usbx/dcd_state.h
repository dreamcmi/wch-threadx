/**
 * SPDX-License-Identifier: Apache-2.0
 * @file dcd_state.h
 * @brief USBFS 和 USBHS 共用的 EP0 缓冲、总线状态和控制线程对象。
 * @details 每个镜像只选一种 IP。驱动先定义端点表 endpoints，再引入本文件。
 */
#ifndef WCH_DCD_STATE_H
#define WCH_DCD_STATE_H

enum
{
    RESET_EVENT = 1,
    SETUP_EVENT = 2,
    POWER_EVENT = 4,
    BUS_RESET = 1,
    SIE_RECOVERY = 2,
    CONTROL_SIZE = 64,
    DIRECTION = 0x80
};

static TX_THREAD controller;
static TX_EVENT_FLAGS_GROUP events;
static _Alignas(16) UCHAR worker_stack[WCH_USBX_CONTROL_STACK_SIZE];
_Static_assert(sizeof(worker_stack) >= TX_MINIMUM_STACK, "USB control stack too small");
#if defined(WCH_USBHS_BURST) || defined(WCH_USBX_CH569)
static _Alignas(4) UCHAR ep0[CONTROL_SIZE] WCH_USBHS_DMA;
#else
static _Alignas(4) UCHAR ep0[CONTROL_SIZE];
#endif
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

#ifdef WCH_USBX_ISO
/** @brief 一个服务间隔只收发一包。直接检查原始包长，排除高速多事务位。
 *  @param limit 当前速度、端点和缓冲模式允许的单包上限。
 */
static inline UINT iso_descriptor_valid(const UX_SLAVE_ENDPOINT *ep, UINT limit)
{
    const UX_ENDPOINT_DESCRIPTOR *descriptor = &ep->ux_slave_endpoint_descriptor;
    return (descriptor->bEndpointAddress & 0x7fu) && descriptor->bInterval >= 1u &&
           descriptor->bInterval <= 16u && descriptor->wMaxPacketSize &&
           descriptor->wMaxPacketSize <= limit &&
           descriptor->wMaxPacketSize <= UX_SLAVE_REQUEST_DATA_MAX_LENGTH;
}
#endif

/** @brief EP0 共用控制状态。双向模式下按编号和传输方向查找非零端点。 */
static inline WCH_ENDPOINT *endpoint_slot(UINT number, UINT in)
{
#ifdef WCH_USBHS_TX_AF
    if (in && number > AF_OFFSET && number < AF_OFFSET + ENDPOINTS)
        return &endpoints[IN_OFFSET + number];
#endif
    if (number >= ENDPOINTS)
        return UX_NULL;
#ifdef UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT
    if (number && in)
        return &endpoints[IN_OFFSET + number];
#else
    (void)in;
#endif
    return &endpoints[number];
}

/** @brief 发布 DMA 地址和数据后再交出 ACK，完成后再访问缓冲区。 */
#ifdef WCH_USBFS_FAST_IRQ
__attribute__((always_inline))
#endif
static inline void dma_fence(void)
{
    __asm__ volatile("fence iorw, iorw" ::: "memory");
}

#endif
