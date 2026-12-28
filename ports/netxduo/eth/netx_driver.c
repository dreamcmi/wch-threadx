/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_driver.c
 * @brief WCH ETH MAC 的 NetX Duo IPv4 驱动，支持链式描述符和连续接收环。
 */
#include "netx_driver.h"
#include "nx_packet.h"
#include "ethernet.h"
#include <string.h>

#if defined(WCH_NETX_PPPOE_CLIENT) && defined(WCH_NETX_PPPOE_SERVER)
#error "A physical MAC can deliver PPPoE packets to one role only"
#elif defined(WCH_NETX_PPPOE_CLIENT)
#include "nx_pppoe_client.h"
#define WCH_PPPOE_RX _nx_pppoe_client_packet_deferred_receive
#elif defined(WCH_NETX_PPPOE_SERVER)
#include "nx_pppoe_server.h"
#define WCH_PPPOE_RX _nx_pppoe_server_packet_deferred_receive
#endif

#ifdef WCH_PPPOE_RX
/* 以太头 14 字节，PPPoE 头 6 字节，PPP 协议号 2 字节，再给对齐保留 2 字节。 */
_Static_assert(NX_PHYSICAL_HEADER >= 24, "PPPoE requires NX_PHYSICAL_HEADER >= 24");
_Static_assert(NX_LINK_PPPOE_DISCOVERY_SEND != WCH_NETX_POLL &&
                   NX_LINK_PPPOE_SESSION_SEND != WCH_NETX_POLL &&
                   NX_LINK_PPPOE_DISCOVERY_SEND != WCH_NETX_TX_FREE &&
                   NX_LINK_PPPOE_SESSION_SEND != WCH_NETX_TX_FREE,
               "PPPoE command overlaps WCH driver command");
enum
{
    PPPOE_DISCOVERY = 0x8863,
    PPPOE_SESSION = 0x8864,
    PPPOE_HEADER = 6,
    PPP_HEADER = 2
};
#endif

#ifndef WCH_ETH_RX_COUNT
#define WCH_ETH_RX_COUNT 4
#endif

#ifndef WCH_ETH_TX_CHECKSUM
#define WCH_ETH_TX_CHECKSUM 0
#endif

#if WCH_ETH_RX_CHECKSUM
#define MAC_RX_CAPS                                                                                \
    (NX_INTERFACE_CAPABILITY_TCP_RX_CHECKSUM | NX_INTERFACE_CAPABILITY_UDP_RX_CHECKSUM)
#else
#define MAC_RX_CAPS 0u
#endif

#if WCH_ETH_TX_CHECKSUM
#define MAC_TX_CAPS                                                                                \
    (NX_INTERFACE_CAPABILITY_IPV4_TX_CHECKSUM | NX_INTERFACE_CAPABILITY_TCP_TX_CHECKSUM |          \
     NX_INTERFACE_CAPABILITY_UDP_TX_CHECKSUM | NX_INTERFACE_CAPABILITY_ICMPV4_TX_CHECKSUM)
#else
#define MAC_TX_CAPS 0u
#endif

#if WCH_ETH_RX_CHECKSUM || WCH_ETH_TX_CHECKSUM
#define MAC_CHECKSUM_CAPS (MAC_RX_CAPS | MAC_TX_CAPS)
#endif

#ifndef WCH_ETH_RX_BYTES
#define WCH_ETH_RX_BYTES ETH_MAX_PACKET_SIZE
#endif

#ifndef WCH_ETH_RX_TAIL_PAD
#define WCH_ETH_RX_TAIL_PAD 0u
#endif

#ifndef WCH_ETH_TX_ALIGN_4
#define WCH_ETH_TX_ALIGN_4 0
#endif

enum
{
    RX_COUNT = WCH_ETH_RX_COUNT,
    TX_COUNT = WCH_ETH_TX_COUNT,
    MTU = 1500,
    HEADER = 14,
    FCS = 4,
    OFFSET = 2,
    RX_BYTES = WCH_ETH_RX_BYTES,
    TX_STRIDE = (MTU + HEADER + 31u) & ~31u,
    IPV4 = 0x0800,
    IPV6 = 0x86dd,
    ARP = 0x0806,
    RARP = 0x8035,
    DMA_IRQ = ETH_DMA_IT_NIS | ETH_DMA_IT_AIS | ETH_DMA_IT_R | ETH_DMA_IT_T | ETH_DMA_IT_RBU |
              ETH_DMA_IT_FBE | ETH_DMA_IT_TU,
    IRQ_MASK = DMA_IRQ | WCH_ETH_PHY_IRQ
};

_Static_assert(sizeof(ETH_DMADESCTypeDef) == 16, "ETH DMA descriptor layout");
_Static_assert(NX_PHYSICAL_HEADER >= HEADER + OFFSET &&
                   WCH_NETX_PAYLOAD >= OFFSET + RX_BYTES + WCH_ETH_RX_TAIL_PAD,
               "NetX Ethernet packet layout");

static _Alignas(32) WCH_NETX_DMA ETH_DMADESCTypeDef rx[RX_COUNT], tx[TX_COUNT];
#if WCH_ETH_TX_ALIGN_4
static _Alignas(32) WCH_NETX_DMA UCHAR tx_bounce[TX_COUNT][TX_STRIDE];
#endif
static NX_PACKET *rx_packet[RX_COUNT], *tx_packet[TX_COUNT];
static NX_IP *owner;
static NX_INTERFACE *interface;
static UCHAR mac[6];
static UINT rx_head, tx_head, tx_tail, tx_used, enabled, ready;
static ULONG tx_tail_since;
static volatile UINT bus_error;
static volatile ULONG rx_interrupts, rx_unavailable;
static volatile UINT resume_rx;
#ifdef WCH_ETH_NEEDS_RBU_WORKAROUND
static UINT rbu_workaround;
#endif
static ULONG stopped_at;
static struct
{
    ULONG received, sent, errors, exhausted, copied_chains, restarts;
#if WCH_ETH_TX_ALIGN_4
    ULONG tx_full; /* 已计入 errors，单列便于区分发送环饱和与硬件错误。 */
#endif
#if WCH_ETH_RX_GAP_RECOVERY
    ULONG rx_gaps, rx_max_gap; /* 跨过的槽数和最大连续间隔，不代表实际丢包数。 */
#endif
} stats;

/** @brief 设备寄存器与无数据缓存的 SRAM 之间也要排序，避免 OWN 先于地址和数据可见。 */
static inline void dma_fence(void)
{
    __asm__ volatile("fence iorw, iorw" ::: "memory");
}

#ifdef WCH_NETX_MULTICAST
/* IGMP 启用时另登记 224.0.0.1。不同组可能映射到同一 MAC，逐次登记便于单独退出。 */
typedef struct
{
    ULONG high, low;
} multicast_mac;
#ifdef FEATURE_NX_IPV6
#define WCH_GROUP_COUNT (2u * NX_MAX_MULTICAST_GROUPS + 2u)
#else
#define WCH_GROUP_COUNT (NX_MAX_MULTICAST_GROUPS + 1u)
#endif
static multicast_mac multicast_macs[WCH_GROUP_COUNT];
static UINT multicast_count;

/** @brief 地址 0 仍匹配本机。仅 IPv4 时地址 1 比较目的 MAC 前三字节 01:00:5e。
 *  @details 在 MAC 初始化后和首个加入、最后一个退出时调用。尾三字节由软件核对。
 */
static void multicast_filter(void)
{
#ifdef FEATURE_NX_IPV6
    /* 双栈会同时加入 33:33 与 01:00:5e 地址，按完整 MAC 在协议入口复核。 */
    if (multicast_count)
        ETH->MACFFR |= ETH_MACFFR_PAM;
    else
        ETH->MACFFR &= ~ETH_MACFFR_PAM;
#else
    if (multicast_count)
    {
        ETH->MACA1LR = 0x005e0001u;
        ETH->MACA1HR = ETH_MACA1HR_AE | ETH_MAC_AddressMask_Byte4 | ETH_MAC_AddressMask_Byte5 |
                       ETH_MAC_AddressMask_Byte6;
    }
    else
        ETH->MACA1HR = 0;
#endif
}

/** @brief IP 保护锁内维护组播地址。断链期间只更新软件表，重建 MAC 时恢复过滤。
 *  @param request NetX 提供的接口及组播物理地址。
 *  @return 成功、接口或地址非法、表满或无此登记。
 */
static UINT multicast_update(const NX_IP_DRIVER *request)
{
    if (!owner || request->nx_ip_driver_ptr != owner ||
        request->nx_ip_driver_interface != interface)
        return NX_INVALID_INTERFACE;
    ULONG low = request->nx_ip_driver_physical_address_lsw;
    ULONG high = request->nx_ip_driver_physical_address_msw;
    if (
#ifdef FEATURE_NX_IPV6
        high != 0x3333u &&
#endif
        (high != NX_IP_MULTICAST_UPPER || (low & ~NX_IP_MULTICAST_MASK) != NX_IP_MULTICAST_LOWER))
        return NX_NOT_SUPPORTED;
    if (request->nx_ip_driver_command == NX_LINK_MULTICAST_JOIN)
    {
        if (multicast_count == WCH_GROUP_COUNT)
            return NX_NO_MORE_ENTRIES;
        multicast_macs[multicast_count++] = (multicast_mac){high, low};
        if (ready && multicast_count == 1)
            multicast_filter();
    }
    else
    {
        UINT i = 0;
        while (i < multicast_count &&
               (multicast_macs[i].low != low || multicast_macs[i].high != high))
            ++i;
        if (i == multicast_count)
            return NX_ENTRY_NOT_FOUND;
        multicast_macs[i] = multicast_macs[--multicast_count];
        if (ready && !multicast_count)
            multicast_filter();
    }
    return NX_SUCCESS;
}

/** @brief 换包前检查已登记的目的 MAC。完整的 IP 组地址由 NetX 核对。
 *  @param frame 含 14 字节以太头的接收帧。
 *  @return 已加入对应的组播 MAC 时非零。
 */
static int multicast_member(const UCHAR *frame)
{
    ULONG high = ((ULONG)frame[0] << 8) | frame[1];
    ULONG low =
        ((ULONG)frame[2] << 24) | ((ULONG)frame[3] << 16) | ((ULONG)frame[4] << 8) | frame[5];
    for (UINT i = 0; i < multicast_count; ++i)
        if (multicast_macs[i].low == low && multicast_macs[i].high == high)
            return 1;
    return 0;
}
#endif

/** @brief 先清本次中断源，收包和释放都推迟到持有 IP 保护锁的线程。 */
void wch_eth_isr(void)
{
    uint32_t flags = ETH->DMASR & IRQ_MASK;
    ETH->DMASR = flags;
    if (flags & ETH_DMA_IT_R)
        ++rx_interrupts;
    if (flags & ETH_DMA_IT_RBU)
    {
        ++rx_unavailable;
#if WCH_ETH_RX_RING
        /* DMA 尚未拿到接收槽前可能重复报告 RBU，先让 IP 线程有机会回收描述符。 */
        ETH->DMAIER &= ~ETH_DMA_IT_RBU;
#endif
        resume_rx = 1;
    }
    if (flags & (ETH_DMA_IT_FBE | ETH_DMA_IT_TU))
        bus_error = 1;
    _nx_ip_driver_deferred_processing(owner);
}

/** @brief 预留两字节使 14 字节以太头之后的 IPv4/ARP 首地址按 ULONG 对齐。 */
static void arm_rx(UINT slot, NX_PACKET *packet)
{
    rx_packet[slot] = packet;
    rx[slot].Buffer1Addr = (uintptr_t)(packet->nx_packet_data_start + OFFSET);
    dma_fence();
    rx[slot].Status = ETH_DMARxDesc_OWN;
}

/** @brief 仅在 DMA 已复位、不会再引用包内存时释放尚未回收的描述符。 */
static void release_ring(void)
{
    for (UINT i = 0; i < TX_COUNT; ++i)
    {
        if (tx_packet[i])
            nx_packet_transmit_release(tx_packet[i]);
        tx_packet[i] = NX_NULL;
    }
    for (UINT i = 0; i < RX_COUNT; ++i)
    {
        if (rx_packet[i])
            nx_packet_release(rx_packet[i]);
        rx_packet[i] = NX_NULL;
    }
    rx_head = tx_head = tx_tail = tx_used = 0;
}

/** @brief MAC 在链路建立前不启动，初始化失败时保留关闭的 IRQ。 */
static UINT prepare_mac(void)
{
    NVIC_DisableIRQ(ETH_IRQn);
    ready = 0;
    if (!wch_eth_init(mac))
        return NX_NOT_SUCCESSFUL;
#ifdef WCH_NETX_MULTICAST
    multicast_filter();
#endif
    bus_error = 0;
    resume_rx = 0;
#ifdef WCH_ETH_NEEDS_RBU_WORKAROUND
    rbu_workaround = WCH_ETH_NEEDS_RBU_WORKAROUND();
#endif
    for (UINT i = 0; i < RX_COUNT; ++i)
    {
        NX_PACKET *packet;
        if (nx_packet_allocate(owner->nx_ip_default_packet_pool, &packet, NX_RECEIVE_PACKET,
                               NX_NO_WAIT) != NX_SUCCESS)
        {
            release_ring();
            return NX_NO_PACKET;
        }
#if WCH_ETH_RX_RING
        /* MAC 软复位后的 DSL 为零。每帧仅一个缓冲区，末槽由硬件回绕到 DMARDLAR。 */
        rx[i].ControlBufferSize = RX_BYTES | (i + 1 == RX_COUNT ? ETH_DMARxDesc_RER : 0u);
        rx[i].Buffer2NextDescAddr = 0;
#else
        rx[i].ControlBufferSize = ETH_DMARxDesc_RCH | RX_BYTES;
        rx[i].Buffer2NextDescAddr = (uintptr_t)&rx[(i + 1) % RX_COUNT];
#endif
        arm_rx(i, packet);
    }
    for (UINT i = 0; i < TX_COUNT; ++i)
    {
        tx[i].Status = ETH_DMATxDesc_TCH;
        tx[i].Buffer2NextDescAddr = (uintptr_t)&tx[(i + 1) % TX_COUNT];
    }
    dma_fence();
    ETH->DMARDLAR = (uintptr_t)rx;
    ETH->DMATDLAR = (uintptr_t)tx;
    ready = 1;
    return NX_SUCCESS;
}

/** @brief 先停 DMA 再归还在途包，重连后不再发送断线前的帧。 */
static void stop_mac(void)
{
    NVIC_DisableIRQ(ETH_IRQn);
    wch_eth_stop();
    dma_fence();
    ready = 0;
    stopped_at = tx_time_get();
    release_ring();
    if (interface->nx_interface_link_up)
    {
        interface->nx_interface_link_up = NX_FALSE;
        _nx_ip_driver_link_status_event(owner, interface->nx_interface_index);
    }
}

#if WCH_ETH_TX_ALIGN_4 || defined(WCH_PPPOE_RX)
/** @brief 与 nx_packet_transmit_release 一致，判断包是否仍挂在 TCP 重传队列上。
 *  @param packet 在 IP 保护锁下检查的发送包。
 *  @return 非零表示 NetX 仍需保留此包以处理 ACK 或重传。
 */
static int tcp_queued(const NX_PACKET *packet)
{
    const NX_PACKET *next = packet->nx_packet_union_next.nx_packet_tcp_queue_next;
    return next != (NX_PACKET *)NX_PACKET_ALLOCATED && next != (NX_PACKET *)NX_PACKET_FREE;
}
#endif

#ifdef WCH_PPPOE_RX
/** @brief 在复制或登记 DMA 地址和长度后，恢复 TCP 队列中原包的 IP 视图。
 *  @param packet 仍由驱动持有的发送包。
 *  @param type 帧的 EtherType。
 *  @details PPPoE 与 PPP 的 8 字节头仍留在 DMA 缓冲区中，仅调整 NetX 元数据。
 *           发送失败也须先复原，便于 nx_packet_transmit_release 正确退回 TCP 头。
 */
static inline void restore_tx(NX_PACKET *packet, UINT type)
{
    if (type == PPPOE_SESSION && packet->nx_packet_length >= PPPOE_HEADER + PPP_HEADER &&
        tcp_queued(packet))
    {
        packet->nx_packet_prepend_ptr += PPPOE_HEADER + PPP_HEADER;
        packet->nx_packet_length -= PPPOE_HEADER + PPP_HEADER;
    }
}

/** @brief 发现帧允许空负载，会话帧须单播且有 PPP 协议号。
 *  @param frame 已通过 DMA 完整性检查的帧。
 *  @param length 包含以太头和 FCS 的帧长度。
 *  @param type 帧的 EtherType。
 *  @return 仅在 PPPoE 头和声明的负载都在帧内时非零。
 */
static int pppoe_valid(const UCHAR *frame, UINT length, UINT type)
{
    if ((type != PPPOE_DISCOVERY && type != PPPOE_SESSION) || length < HEADER + PPPOE_HEADER + FCS)
        return 0;
    const UCHAR *p = frame + HEADER;
    UINT payload = ((UINT)p[4] << 8) | p[5];
    return p[0] == 0x11 && payload <= length - HEADER - PPPOE_HEADER - FCS &&
           (type == PPPOE_DISCOVERY || (!(frame[0] & 1u) && p[1] == 0 && payload >= PPP_HEADER));
}
#else
#define restore_tx(packet, type) ((void)0)
#define pppoe_valid(frame, length, type) 0
#endif

/** @brief 仅回收 DMA 已交还 OWN 的发送槽，按需归还关联的原包。
 *  @param force 非零时也归还尚未确认的 TCP 包。平时等 ACK，避免同批旧 ACK 触发
 *               虚假快速重传。队头停留满 50 ms 后由下一次 poll_link 强制回收。
 */
static void reclaim_tx(int force)
{
    while (tx_used && !(tx[tx_tail].Status & ETH_DMATxDesc_OWN))
    {
#if WCH_ETH_TX_ALIGN_4
        NX_PACKET *p = tx_packet[tx_tail];
        if (!force && p && tcp_queued(p))
            break;
#else
        (void)force;
#endif
        dma_fence();
        if (tx[tx_tail].Status & ETH_DMATxDesc_ES)
            ++stats.errors;
        else
            ++stats.sent;
        if (tx_packet[tx_tail])
        {
            nx_packet_transmit_release(tx_packet[tx_tail]);
            tx_packet[tx_tail] = NX_NULL;
        }
        tx_tail = (tx_tail + 1) % TX_COUNT;
        --tx_used;
        tx_tail_since = tx_time_get();
    }
}

/** @brief 重试间隔留给 PHY 完成关闭，等待期间不阻塞 IP 线程。 */
static void poll_link(void)
{
    if (!ready)
    {
        if (tx_time_get() - stopped_at >= TX_TIMER_TICKS_PER_SECOND / 2)
        {
            ++stats.restarts;
            if (prepare_mac() != NX_SUCCESS)
            {
                ++stats.errors;
                stop_mac();
            }
        }
        return;
    }
    int link = wch_eth_link();
    if (bus_error || link < 0)
    {
        ++stats.errors;
        stop_mac();
    }
    else if (!link && interface->nx_interface_link_up)
        stop_mac();
    else if (link && !interface->nx_interface_link_up)
    {
        ETH->DMASR = IRQ_MASK;
        ETH->DMAIER = IRQ_MASK;
        NVIC_ClearPendingIRQ(ETH_IRQn);
        NVIC_SetPriority(ETH_IRQn, 0x80);
        NVIC_EnableIRQ(ETH_IRQn);
        ETH_Start();
        interface->nx_interface_link_up = NX_TRUE;
        _nx_ip_driver_link_status_event(owner, interface->nx_interface_index);
    }
    else if (link)
    {
        reclaim_tx(0);
        if (tx_used && tx_time_get() - tx_tail_since >= TX_TIMER_TICKS_PER_SECOND / 20)
            reclaim_tx(1);
    }
}

/** @brief 写入 14 字节以太网帧头（目的 MAC、本机 MAC 和帧类型）。 */
static void write_eth_header(UCHAR *header, const NX_IP_DRIVER *request, UINT type)
{
    ULONG high = request->nx_ip_driver_physical_address_msw;
    ULONG low = request->nx_ip_driver_physical_address_lsw;
    header[0] = high >> 8;
    header[1] = high;
    header[2] = low >> 24;
    header[3] = low >> 16;
    header[4] = low >> 8;
    header[5] = low;
    memcpy(header + 6, mac, sizeof(mac));
    header[12] = type >> 8;
    header[13] = type;
}

#if WCH_ETH_TX_ALIGN_4
/** @brief 将 4 字节对齐的载荷快速复制到 2 mod 4 的以太帧载荷区，全程保持 32 位对齐访存。
 *  @param dst 对齐发送槽的载荷起点（frame + 14，即 2 mod 4）。
 *  @param src 源载荷起点。
 *  @param length 载荷字节数。
 */
static void copy_aligned_payload(UCHAR *dst, const UCHAR *src, ULONG length)
{
    if ((((uintptr_t)src & 3u) != 0u) || length < 4u)
    {
        memcpy(dst, src, length);
        return;
    }
    const uint32_t *s = (const uint32_t *)src;
    uint32_t *d = (uint32_t *)(dst + 2u);
    uint32_t cur = *s++;
    dst[0] = (UCHAR)cur;
    dst[1] = (UCHAR)(cur >> 8);
    uint32_t carry = cur >> 16;
    ULONG words = (length - 4u) >> 2;
    while (words >= 4u)
    {
        uint32_t w0 = s[0], w1 = s[1], w2 = s[2], w3 = s[3];
        s += 4;
        d[0] = carry | (w0 << 16);
        d[1] = (w0 >> 16) | (w1 << 16);
        d[2] = (w1 >> 16) | (w2 << 16);
        d[3] = (w2 >> 16) | (w3 << 16);
        carry = w3 >> 16;
        d += 4;
        words -= 4u;
    }
    while (words--)
    {
        uint32_t next = *s++;
        *d++ = carry | (next << 16);
        carry = next >> 16;
    }
    UCHAR *tail = (UCHAR *)d;
    tail[0] = (UCHAR)carry;
    tail[1] = (UCHAR)(carry >> 8);
    ULONG rem = length & 3u;
    if (rem)
    {
        const UCHAR *src_tail = (const UCHAR *)s;
        for (ULONG i = 0; i < rem; ++i)
            tail[2u + i] = src_tail[i];
    }
}
#endif

/** @brief 使用现有头部预留区或对齐发送槽发送单帧，不移动 NetX 的 IP 指针。 */
static UINT send_frame(NX_IP_DRIVER *request, UINT type)
{
    NX_PACKET *packet = request->nx_ip_driver_packet;
    reclaim_tx(0);
    if (tx_used == TX_COUNT)
    {
        reclaim_tx(1);
#if WCH_ETH_TX_ALIGN_4
        if (tx_used == TX_COUNT)
            ++stats.tx_full;
#endif
    }
    if (!interface->nx_interface_link_up || tx_used == TX_COUNT || packet->nx_packet_length > MTU ||
        (!WCH_ETH_TX_ALIGN_4 &&
         packet->nx_packet_prepend_ptr - packet->nx_packet_data_start < HEADER))
    {
        ++stats.errors;
        restore_tx(packet, type);
        nx_packet_transmit_release(packet);
        return NX_NOT_SUCCESSFUL;
    }
    uint32_t desc_flags =
        ETH_DMATxDesc_TCH | ETH_DMATxDesc_FS | ETH_DMATxDesc_LS | ETH_DMATxDesc_OWN;
#if WCH_ETH_TX_CHECKSUM
    if (type == IPV4)
    {
        ULONG cap = packet->nx_packet_interface_capability_flag;
        if (cap &
            (NX_INTERFACE_CAPABILITY_TCP_TX_CHECKSUM | NX_INTERFACE_CAPABILITY_UDP_TX_CHECKSUM |
             NX_INTERFACE_CAPABILITY_ICMPV4_TX_CHECKSUM))
            desc_flags |= ETH_DMATxDesc_CIC_TCPUDPICMP_Full;
        else if (cap & NX_INTERFACE_CAPABILITY_IPV4_TX_CHECKSUM)
            desc_flags |= ETH_DMATxDesc_CIC_IPV4Header;
    }
#endif
#if WCH_ETH_TX_ALIGN_4
    /* 部分芯片（如 CH32H417）的 ETH TX DMA 忽略 Buffer1Addr 低 2 位，要求 4 字节对齐。
       以太头 14 字节使 NetX 原地帧头位于 2 mod 4，因此复制到对齐发送槽。 */
    UCHAR *frame = tx_bounce[tx_head];
    write_eth_header(frame, request, type);
    ULONG copied = packet->nx_packet_length;
    if (packet->nx_packet_next)
    {
        UINT status = nx_packet_data_extract_offset(packet, 0, frame + HEADER,
                                                    packet->nx_packet_length, &copied);
        ULONG expected = packet->nx_packet_length;
        if (status || copied != expected)
        {
            ++stats.errors;
            restore_tx(packet, type);
            nx_packet_transmit_release(packet);
            return NX_INVALID_PACKET;
        }
        ++stats.copied_chains;
    }
    else
        copy_aligned_payload(frame + HEADER, packet->nx_packet_prepend_ptr, copied);
    /* DMA 只读发送槽。UDP 和控制包复制后立即归还，给 RX 换包留出主池余量。
       TCP 数据包仍交由 reclaim_tx 处理，避免提前标记 NX_DRIVER_TX_DONE。 */
    restore_tx(packet, type);
    /* DTLS 也借用 TCP 队列字段保存握手包。收到 HelloVerifyRequest 前必须已标记
       NX_DRIVER_TX_DONE，不能让 UDP 等待 TCP ACK 或轮询超时。此处 DMA 只访问副本。 */
    if (tcp_queued(packet)
#ifdef NX_SECURE_ENABLE_DTLS
        && !(type == IPV4 && copied >= 20 && frame[HEADER + 9] == NX_PROTOCOL_UDP) &&
        !(type == IPV6 && copied >= 40 && frame[HEADER + 6] == NX_PROTOCOL_UDP)
#endif
    )
        tx_packet[tx_head] = packet;
    else
    {
        tx_packet[tx_head] = NX_NULL;
        nx_packet_transmit_release(packet);
    }
    tx[tx_head].Buffer1Addr = (uintptr_t)frame;
    tx[tx_head].ControlBufferSize = copied + HEADER;
    if (tx_used + 4u >= TX_COUNT)
        desc_flags |= ETH_DMATxDesc_IC;
#else
    /* CH32FV2x_V3xRM 27.1.6.4.1 要求一帧只用一个描述符和一个缓冲区。 */
    if (packet->nx_packet_next)
    {
        NX_PACKET *flat;
        ULONG copied;
        if (nx_packet_allocate(owner->nx_ip_default_packet_pool, &flat, NX_PHYSICAL_HEADER,
                               NX_NO_WAIT) != NX_SUCCESS)
        {
            ++stats.exhausted;
            restore_tx(packet, type);
            nx_packet_transmit_release(packet);
            return NX_NO_PACKET;
        }
        UINT status = nx_packet_data_extract_offset(packet, 0, flat->nx_packet_prepend_ptr,
                                                    packet->nx_packet_length, &copied);
        ULONG expected = packet->nx_packet_length;
        restore_tx(packet, type);
        nx_packet_transmit_release(packet);
        if (status || copied != expected)
        {
            nx_packet_release(flat);
            return NX_INVALID_PACKET;
        }
        flat->nx_packet_append_ptr = flat->nx_packet_prepend_ptr + copied;
        flat->nx_packet_length = copied;
        packet = flat;
        ++stats.copied_chains;
    }
    UCHAR *header = packet->nx_packet_prepend_ptr - HEADER;
    write_eth_header(header, request, type);

    tx_packet[tx_head] = packet;
    tx[tx_head].Buffer1Addr = (uintptr_t)header;
    tx[tx_head].ControlBufferSize = packet->nx_packet_length + HEADER;
    restore_tx(packet, type);
    desc_flags |= ETH_DMATxDesc_IC;
#endif
    dma_fence();
    tx[tx_head].Status = desc_flags;
    tx_head = (tx_head + 1) % TX_COUNT;
    if (!tx_used)
        tx_tail_since = tx_time_get();
    ++tx_used;
    dma_fence();
    ETH->DMASR = ETH_DMASR_TBUS;
    ETH->DMATPDR = 0;
    return NX_SUCCESS;
}

#if WCH_ETH_RX_CHECKSUM
/** @brief NetX 以接口为单位跳过 TCP/UDP 校验，驱动负责逐帧检查校验结果。
 *  @param ip 指向以太网帧中的 IPv4 头。
 *  @param length 不含以太头和 FCS 的帧长度。
 *  @param status MAC 交还的 RDES0。
 *  @return TCP/UDP 须未分片且通过校验或符合 IPv4 UDP 零校验和规则。其他协议由栈校验。
 */
static int checksum_valid(const UCHAR *ip, UINT length, uint32_t status)
{
    if (length < 20 || (ip[0] >> 4) != 4)
        return 0;
    if (ip[9] != NX_PROTOCOL_TCP && ip[9] != NX_PROTOCOL_UDP)
        return 1;
    if ((ip[6] & 0x3fu) || ip[7])
        return 0;
    /* CH32FV2x_V3xRM 表 27-18 规定 FT/IPHCE/PCE 为 100 时首部与负载均通过。 */
    const uint32_t mask = ETH_DMARxDesc_FT | ETH_DMARxDesc_IPV4HCE | ETH_DMARxDesc_MAMPCE;
    uint32_t result = status & mask;
    if (result == ETH_DMARxDesc_FT)
        return 1;

    /* 实板将 IPv4 UDP 的零校验和标成 101。RFC 768 和 NetX 均允许发送方省略它。
       先排除首部错误，再按 IHL 和 IP 总长定位 UDP 头，不能把以太网填充当作数据。 */
    if (ip[9] != NX_PROTOCOL_UDP || result != (ETH_DMARxDesc_FT | ETH_DMARxDesc_MAMPCE))
        return 0;
    UINT ihl = (ip[0] & 15u) * 4u;
    UINT total = ((UINT)ip[2] << 8) | ip[3];
    if (ihl < 20 || total < ihl + 8 || total > length)
        return 0;
    const UCHAR *udp = ip + ihl;
    UINT udp_length = ((UINT)udp[4] << 8) | udp[5];
    return udp_length == total - ihl && !udp[6] && !udp[7];
}
#endif

#if WCH_ETH_RX_GAP_RECOVERY
/** @brief 在剩余的扫描范围内找首个已完成槽，保持 DMA 对所有空槽的所有权。
 *  @param limit 本次尚未处理的槽数，包含 rx_head。
 *  @return 从队头到首个完成槽的距离，未找到时返回 limit。
 */
static UINT rx_ready_offset(UINT limit)
{
    /* H417 连续收短 ACK 时可能留下多个仍置 OWN 的描述符。仅在队头未完成时查找。 */
    UINT gap = 1;
    while (gap < limit && (rx[(rx_head + gap) % RX_COUNT].Status & ETH_DMARxDesc_OWN))
        ++gap;
    if (gap == limit)
        return limit;

    /* 观察到后面的完成标志后，按原顺序复核前缀。并发到达的正常帧须优先递交。 */
    dma_fence();
    UINT offset = 0;
    while (offset < gap && (rx[(rx_head + offset) % RX_COUNT].Status & ETH_DMARxDesc_OWN))
        ++offset;
    return offset;
}
#endif

/** @brief 每次最多处理一圈。先补充新包再投递旧包，包池耗尽时直接复用原槽。 */
static void receive_frames(void)
{
    static const UCHAR broadcast[] = {255, 255, 255, 255, 255, 255};
    for (UINT n = 0; n < RX_COUNT; ++n)
    {
        UINT slot = rx_head;
        uint32_t status = rx[slot].Status;
        if (status & ETH_DMARxDesc_OWN)
        {
#if WCH_ETH_RX_GAP_RECOVERY
            UINT gap = rx_ready_offset(RX_COUNT - n);
            if (gap == RX_COUNT - n)
                break;
            stats.rx_gaps += gap;
            if (gap > stats.rx_max_gap)
                stats.rx_max_gap = gap;
            n += gap;
            slot = (slot + gap) % RX_COUNT;
            status = rx[slot].Status;
#else
            break;
#endif
        }
        dma_fence();
        rx_head = (slot + 1) % RX_COUNT;
        NX_PACKET *packet = rx_packet[slot], *replacement;
        UCHAR *frame = packet->nx_packet_data_start + OFFSET;
        UINT length = (status & ETH_DMARxDesc_FL) >> 16;
        UINT type = ((UINT)frame[12] << 8) | frame[13];
        const uint32_t complete = ETH_DMARxDesc_FS | ETH_DMARxDesc_LS;
        if ((status & (complete | ETH_DMARxDesc_ES)) != complete || length < HEADER + FCS ||
            length > MTU + HEADER + FCS)
            ++stats.errors;
#if WCH_ETH_RX_CHECKSUM
        else if (type == IPV4 && !checksum_valid(frame + HEADER, length - HEADER - FCS, status))
            ++stats.errors;
#endif
        else if ((type == IPV4 || type == ARP ||
#ifdef FEATURE_NX_IPV6
                  type == IPV6 ||
#endif
                  pppoe_valid(frame, length, type)) &&
                 (!memcmp(frame, mac, 6) ||
#ifdef WCH_NETX_MULTICAST
                  ((type == IPV4 || type == IPV6) && multicast_member(frame)) ||
#endif
                  !memcmp(frame, broadcast, 6)))
        {
            /* 扫描本轮 RX 期间，前面发出的 ACK 可能已经完成。换包前先归还这些包。 */
            NX_PACKET_POOL *pool = owner->nx_ip_default_packet_pool;
            if (tx_used && pool->nx_packet_pool_available <= pool->nx_packet_pool_low_watermark)
                reclaim_tx(1);
            if (nx_packet_allocate(pool, &replacement, NX_RECEIVE_PACKET, NX_NO_WAIT) == NX_SUCCESS)
            {
                arm_rx(slot, replacement);
                packet->nx_packet_prepend_ptr = frame + HEADER;
                packet->nx_packet_length = length - HEADER - FCS;
                packet->nx_packet_append_ptr = frame + length - FCS;
                packet->nx_packet_address.nx_packet_interface_ptr = interface;
                ++stats.received;
                if (type == IPV4
#ifdef FEATURE_NX_IPV6
                    || type == IPV6
#endif
                )
                {
#if WCH_ETH_DIRECT_RX
                    /* 已在 IP 线程的驱动延后处理阶段，直接递交，省去二次排队和唤醒。 */
                    _nx_ip_packet_receive(owner, packet);
#else
                    _nx_ip_packet_deferred_receive(owner, packet);
#endif
                }
#ifdef WCH_PPPOE_RX
                else if (type == PPPOE_DISCOVERY || type == PPPOE_SESSION)
                    WCH_PPPOE_RX(packet);
#endif
                else
                    _nx_arp_packet_deferred_receive(owner, packet);
                continue;
            }
            ++stats.exhausted;
        }
        arm_rx(slot, packet);
    }
    if (resume_rx)
    {
        resume_rx = 0;
#ifdef WCH_ETH_NEEDS_RBU_WORKAROUND
        /* 部分修订版的 RBU 恢复流程要求归还当前描述符的下一项。
           等待 IP 线程换完包后再做，避免 ISR 把仍在使用的包交给 DMA。 */
        if (rbu_workaround)
        {
            for (UINT i = 0; i < RX_COUNT; ++i)
                if (ETH->DMACHRDR == (uintptr_t)&rx[i])
                {
                    rx[(i + 1) % RX_COUNT].Status = ETH_DMARxDesc_OWN;
                    break;
                }
        }
#endif
        dma_fence();
#if WCH_ETH_RX_RING
        uintptr_t current = ETH->DMACHRDR;
        if (current < (uintptr_t)rx || current >= (uintptr_t)&rx[RX_COUNT] ||
            (current - (uintptr_t)rx) % sizeof(rx[0]))
        {
            /* 异常地址不能继续轮询。交给链路线程按总线错误路径复位 MAC。 */
            bus_error = 1;
            return;
        }
        ETH->DMASR = ETH_DMA_IT_RBU;
        ETH->DMAIER |= ETH_DMA_IT_RBU;
#endif
        ETH->DMARPDR = 0;
    }
}

/** @brief 按官方驱动命令配置首个接口的 MTU、MAC 地址和 ARP 映射。 */
static UINT initialize(NX_IP_DRIVER *request)
{
#ifdef WCH_NETX_MULTICAST
    multicast_count = 0;
#endif
    owner = request->nx_ip_driver_ptr;
    interface = request->nx_ip_driver_interface;
    interface->nx_interface_link_up = NX_FALSE;
    wch_eth_mac(mac);
    UINT index = interface->nx_interface_index;
    ULONG high = ((ULONG)mac[0] << 8) | mac[1];
    ULONG low = ((ULONG)mac[2] << 24) | ((ULONG)mac[3] << 16) | ((ULONG)mac[4] << 8) | mac[5];
    if (owner->nx_ip_default_packet_pool->nx_packet_pool_payload_size < WCH_NETX_PAYLOAD ||
        owner->nx_ip_default_packet_pool->nx_packet_pool_total <= RX_COUNT ||
#if WCH_ETH_RX_CHECKSUM || WCH_ETH_TX_CHECKSUM
        nx_ip_interface_capability_set(owner, index, MAC_CHECKSUM_CAPS) ||
#endif
        nx_ip_interface_mtu_set(owner, index, MTU) ||
        nx_ip_interface_physical_address_set(owner, index, high, low, NX_FALSE) ||
        nx_ip_interface_address_mapping_configure(owner, index, NX_TRUE))
    {
        owner = NX_NULL;
        return NX_NOT_SUCCESSFUL;
    }
    UINT status = prepare_mac();
    if (status != NX_SUCCESS)
        stop_mac();
    return status;
}

/** @brief 所有 DMA 队列操作在 NetX 保护锁下串行执行，ISR 只负责确认和通知。 */
static UINT handle_request(NX_IP_DRIVER *request)
{
    switch (request->nx_ip_driver_command)
    {
    case NX_LINK_INTERFACE_ATTACH:
        return owner ? NX_NOT_SUCCESSFUL : NX_SUCCESS;
    case NX_LINK_INITIALIZE:
        return owner ? NX_ALREADY_ENABLED : initialize(request);
    case NX_LINK_ENABLE:
        enabled = owner != NX_NULL;
        return enabled ? NX_SUCCESS : NX_NOT_SUCCESSFUL;
    case NX_LINK_DISABLE:
        enabled = 0;
        if (ready)
            stop_mac();
        return NX_SUCCESS;
    case NX_LINK_UNINITIALIZE:
    case NX_LINK_INTERFACE_DETACH:
        if (owner == request->nx_ip_driver_ptr)
        {
            if (ready)
                stop_mac();
            owner = NX_NULL;
            ready = enabled = 0;
        }
        return NX_SUCCESS;
    case WCH_NETX_POLL:
    {
        if (!owner)
            return NX_NOT_SUCCESSFUL;
        if (enabled)
            poll_link();
        *request->nx_ip_driver_return_ptr = interface->nx_interface_link_up;
        return NX_SUCCESS;
    }
#if WCH_ETH_TX_ALIGN_4
    case WCH_NETX_TX_FREE:
        /* 在 IP 锁内只取快照。满环时和 send_frame 一样收回已完成的 DMA 槽，
           调用方退出驱动、释放 IP 锁后才能等待，不能阻塞收包和 ACK。 */
        if (!request->nx_ip_driver_return_ptr)
            return NX_PTR_ERROR;
        if (!ready || !enabled || !interface->nx_interface_link_up)
            return NX_NOT_SUCCESSFUL;
        reclaim_tx(tx_used == TX_COUNT);
        *request->nx_ip_driver_return_ptr = TX_COUNT - tx_used;
        return NX_SUCCESS;
#endif
    case NX_LINK_DEFERRED_PROCESSING:
        if (ready && interface->nx_interface_link_up)
        {
#if WCH_ETH_TX_ALIGN_4
            /* 先收完本轮突发帧再回收已完成且无需保留的发送包，避免触发 NetX 虚假快速重传。 */
            receive_frames();
            reclaim_tx(0);
#else
            reclaim_tx(1);
            receive_frames();
#endif
        }
        return NX_SUCCESS;
#ifdef WCH_NETX_MULTICAST
    case NX_LINK_MULTICAST_JOIN:
    case NX_LINK_MULTICAST_LEAVE:
        return multicast_update(request);
#endif
#ifdef WCH_PPPOE_RX
    case NX_LINK_PPPOE_DISCOVERY_SEND:
        return send_frame(request, PPPOE_DISCOVERY);
    case NX_LINK_PPPOE_SESSION_SEND:
        return send_frame(request, PPPOE_SESSION);
#endif
    case NX_LINK_PACKET_SEND:
    case NX_LINK_PACKET_BROADCAST:
#ifdef FEATURE_NX_IPV6
        if (request->nx_ip_driver_packet->nx_packet_ip_version == NX_IP_VERSION_V6)
            return send_frame(request, IPV6);
#endif
        return send_frame(request, IPV4);
    case NX_LINK_ARP_SEND:
    case NX_LINK_ARP_RESPONSE_SEND:
        return send_frame(request, ARP);
    case NX_LINK_RARP_SEND:
        return send_frame(request, RARP);
    case NX_LINK_GET_STATUS:
        *request->nx_ip_driver_return_ptr = interface->nx_interface_link_up;
        return NX_SUCCESS;
#if WCH_ETH_RX_CHECKSUM || WCH_ETH_TX_CHECKSUM
    case NX_INTERFACE_CAPABILITY_GET:
        *request->nx_ip_driver_return_ptr = MAC_CHECKSUM_CAPS;
        return NX_SUCCESS;
    case NX_INTERFACE_CAPABILITY_SET:
        /* 本驱动固定能力，避免切换时影响尚未确认的 TCP 包。 */
        return *request->nx_ip_driver_return_ptr == MAC_CHECKSUM_CAPS ? NX_SUCCESS
                                                                      : NX_NOT_SUPPORTED;
#endif
    case NX_LINK_GET_SPEED:
#if WCH_ETH_HAS_100M
        *request->nx_ip_driver_return_ptr = (ETH->MACCR & ETH_Speed_100M) ? 100000000 : 10000000;
#else
        *request->nx_ip_driver_return_ptr = 10000000;
#endif
        return NX_SUCCESS;
    case NX_LINK_GET_DUPLEX_TYPE:
        *request->nx_ip_driver_return_ptr = (ETH->MACCR & ETH_Mode_FullDuplex) != 0;
        return NX_SUCCESS;
    case NX_LINK_GET_INTERFACE_TYPE:
        *request->nx_ip_driver_return_ptr = NX_INTERFACE_TYPE_ETHERNET;
        return NX_SUCCESS;
    case NX_LINK_GET_RX_COUNT:
        *request->nx_ip_driver_return_ptr = stats.received;
        return NX_SUCCESS;
    case NX_LINK_GET_TX_COUNT:
        *request->nx_ip_driver_return_ptr = stats.sent;
        return NX_SUCCESS;
    case NX_LINK_GET_ERROR_COUNT:
        *request->nx_ip_driver_return_ptr = stats.errors;
        return NX_SUCCESS;
    case NX_LINK_GET_ALLOC_ERRORS:
        *request->nx_ip_driver_return_ptr = stats.exhausted;
        return NX_SUCCESS;
    default:
        return NX_UNHANDLED_COMMAND;
    }
}

void wch_netx_driver(NX_IP_DRIVER *request)
{
    request->nx_ip_driver_status = handle_request(request);
}
