/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo TCP 流式分段数据重组示例：按帧头魔数与长度字段正确处理粘包与半包。
 */
#include "nx_example_common.h"

#define TAG "NX_TCP_SEG"

#define FRAME_PORT 5009u
#define FRAME_MAGIC_HI 0xAAu
#define FRAME_MAGIC_LO 0x55u
#define FRAME_HEADER_LEN 4u
#define FRAME_MAX_BODY 64u
#define RX_ACCUM_SIZE 256u

static TX_THREAD g_server_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_server_stack[NX_EX_APP_STACK_SIZE];

#ifdef WCH_NETX_USE_RAM_DRIVER
static TX_THREAD g_feeder_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_feeder_stack[NX_EX_APP_STACK_SIZE];
static NX_TCP_SOCKET g_feeder_socket;
#endif

static NX_PACKET_POOL g_pool;
static EXAMPLE_STACK_ALIGN NX_EXAMPLE_DMA UCHAR g_pool_area[NX_EX_POOL_BYTES];

#ifdef NX_ENABLE_DUAL_PACKET_POOL
static NX_PACKET_POOL g_ctrl_pool;
static EXAMPLE_STACK_ALIGN UCHAR g_ctrl_pool_area[NX_EX_CTRL_POOL_BYTES];
#else
static NX_PACKET_POOL g_ctrl_pool;
static UCHAR g_ctrl_pool_area[1];
#endif

static NX_IP g_ip;
static EXAMPLE_STACK_ALIGN UCHAR g_ip_stack[NX_EX_IP_STACK_SIZE];
static _Alignas(4) UCHAR g_arp_cache[NX_EX_ARP_CACHE_SIZE];
static NX_TCP_SOCKET g_server_socket;

/** @brief 帧重组状态缓冲：连续吞入任意 TCP 分片，吐出完整定界帧。 */
typedef struct
{
    UCHAR buf[RX_ACCUM_SIZE];
    size_t len;
    ULONG frames_parsed;
} frame_parser_t;

static frame_parser_t g_parser;

/** @brief 向字节流累加器追加一段新收到的字节，并循环提取其中所有完整帧。
 *  @details 帧格式：[0xAA][0x55][Len_Hi][Len_Lo][Payload(Len bytes)]。
 *           同时处理一包多帧（粘包）与跨包拆分（半包）。
 */
static void parser_feed(frame_parser_t *p, const UCHAR *data, size_t count)
{
    size_t pos = 0u;
    while (pos < count)
    {
        size_t space = sizeof(p->buf) - p->len;
        size_t take = (count - pos < space) ? (count - pos) : space;
        memcpy(p->buf + p->len, data + pos, take);
        p->len += take;
        pos += take;

        for (;;)
        {
            /* 1. 寻找 2 字节帧头魔数 0xAA 0x55，自动丢弃同步前的杂散字节。 */
            size_t sync = 0u;
            while (sync + 1u < p->len &&
                   !(p->buf[sync] == FRAME_MAGIC_HI && p->buf[sync + 1u] == FRAME_MAGIC_LO))
            {
                ++sync;
            }
            if (sync > 0u)
            {
                memmove(p->buf, p->buf + sync, p->len - sync);
                p->len -= sync;
            }

            /* 2. 不足 4 字节帧头：属于半包，等待下一个 TCP 分片。 */
            if (p->len < FRAME_HEADER_LEN)
            {
                break;
            }

            UINT body_len = ((UINT)p->buf[2] << 8) | (UINT)p->buf[3];
            if (body_len > FRAME_MAX_BODY)
            {
                /* 非法长度：跳过首个魔数字节继续重新同步。 */
                memmove(p->buf, p->buf + 1u, p->len - 1u);
                p->len -= 1u;
                continue;
            }

            size_t total_len = FRAME_HEADER_LEN + (size_t)body_len;
            /* 3. 帧体尚未收齐：半包，继续等待后续 TCP 数据到达。 */
            if (p->len < total_len)
            {
                break;
            }

            /* 4. 完整帧就绪！输出解析结果并消费该帧，继续检查缓冲中是否还有粘包帧。 */
            CHAR preview[FRAME_MAX_BODY + 1u];
            memcpy(preview, p->buf + FRAME_HEADER_LEN, body_len);
            preview[body_len] = '\0';
            ++p->frames_parsed;
            EXAMPLE_LOG_INFO(TAG, "frame #%lu parsed (%u B): %s", p->frames_parsed, body_len,
                             preview);

            if (p->len > total_len)
            {
                memmove(p->buf, p->buf + total_len, p->len - total_len);
            }
            p->len -= total_len;
        }
    }
}

#ifdef WCH_NETX_USE_RAM_DRIVER
/** @brief 向本地 TCP 套接字发送任意字节切片的辅助函数。 */
static UINT send_chunk(NX_TCP_SOCKET *sock, const UCHAR *bytes, ULONG len)
{
    NX_PACKET *pkt = NX_NULL;
    UINT status = nx_packet_allocate(&g_pool, &pkt, NX_TCP_PACKET, example_ms_to_ticks(1000u));
    if (status != NX_SUCCESS)
    {
        return status;
    }
    status = nx_packet_data_append(pkt, (VOID *)(uintptr_t)bytes, len, &g_pool,
                                   example_ms_to_ticks(1000u));
    if (status == NX_SUCCESS)
    {
        status = nx_tcp_socket_send(sock, pkt, example_ms_to_ticks(1000u));
    }
    if (status != NX_SUCCESS)
    {
        EXAMPLE_CHECK(nx_packet_release(pkt));
    }
    return status;
}

/** @brief RAM 驱动自测发包线程：刻意构造半包拆分与双帧粘包发送至本机 5009 端口。 */
static void feeder_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    (void)tx_thread_sleep(example_ms_to_ticks(300u));

    EXAMPLE_CHECK(nx_tcp_socket_create(&g_ip, &g_feeder_socket, "seg_feeder", NX_IP_NORMAL,
                                       NX_DONT_FRAGMENT, NX_IP_TIME_TO_LIVE, NX_EX_TCP_WINDOW,
                                       NX_NULL, NX_NULL));
    EXAMPLE_CHECK(
        nx_tcp_client_socket_bind(&g_feeder_socket, NX_ANY_PORT, example_ms_to_ticks(1000u)));
    EXAMPLE_CHECK(nx_tcp_client_socket_connect(&g_feeder_socket, NX_EX_LOCAL_IP, FRAME_PORT,
                                               example_ms_to_ticks(2000u)));

    /* 构造 3 帧连续字节流：Frame1("ALPHA"), Frame2("BETA-123"), Frame3("GAMMA") */
    static const UCHAR stream[] = {
        0xAAu, 0x55u, 0x00u, 0x05u, 'A',   'L', 'P', 'H', 'A', 0xAAu,
        0x55u, 0x00u, 0x08u, 'B',   'E',   'T', 'A', '-', '1', '2',
        '3',   0xAAu, 0x55u, 0x00u, 0x05u, 'G', 'A', 'M', 'M', 'A',
    };

    /* 刻意按 3 B（半个帧头）+ 14 B（跨帧粘包）+ 余下字节分三次发送，验证重组器鲁棒性。 */
    EXAMPLE_CHECK(send_chunk(&g_feeder_socket, stream, 3u));
    (void)tx_thread_sleep(example_ms_to_ticks(50u));
    EXAMPLE_CHECK(send_chunk(&g_feeder_socket, stream + 3u, 14u));
    (void)tx_thread_sleep(example_ms_to_ticks(50u));
    EXAMPLE_CHECK(send_chunk(&g_feeder_socket, stream + 17u, (ULONG)(sizeof(stream) - 17u)));
    (void)tx_thread_sleep(example_ms_to_ticks(100u));

    (void)nx_tcp_socket_disconnect(&g_feeder_socket, example_ms_to_ticks(1000u));
    (void)nx_tcp_client_socket_unbind(&g_feeder_socket);
    EXAMPLE_CHECK(nx_tcp_socket_delete(&g_feeder_socket));
}
#endif

static void server_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "seg_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "seg_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    EXAMPLE_CHECK(nx_tcp_socket_create(&g_ip, &g_server_socket, "seg_srv", NX_IP_NORMAL,
                                       NX_DONT_FRAGMENT, NX_IP_TIME_TO_LIVE, NX_EX_TCP_WINDOW,
                                       NX_NULL, NX_NULL));
    EXAMPLE_CHECK(nx_tcp_server_socket_listen(&g_ip, FRAME_PORT, &g_server_socket, 2u, NX_NULL));

#ifdef WCH_NETX_USE_RAM_DRIVER
    EXAMPLE_CHECK(tx_thread_create(&g_feeder_thread, "seg_feeder", feeder_thread_entry, 0u,
                                   g_feeder_stack, sizeof(g_feeder_stack), NX_EX_WORKER_PRIO,
                                   NX_EX_WORKER_PRIO, TX_NO_TIME_SLICE, TX_AUTO_START));
#endif

    EXAMPLE_LOG_INFO(TAG, "segmented TCP frame receiver listening on port %u", FRAME_PORT);

    for (;;)
    {
        (void)nx_example_link_poll(&g_ip, NULL);
        UINT acc_rc = nx_tcp_server_socket_accept(&g_server_socket, example_ms_to_ticks(200u));
        if (acc_rc == NX_NO_PACKET || acc_rc == NX_NOT_CONNECTED)
        {
            example_platform_heartbeat(g_parser.frames_parsed);
            continue;
        }
        if (acc_rc == NX_SUCCESS)
        {
            g_parser.len = 0u;
            for (;;)
            {
                (void)nx_example_link_poll(&g_ip, NULL);
                NX_PACKET *pkt = NX_NULL;
                UINT rx_rc =
                    nx_tcp_socket_receive(&g_server_socket, &pkt, example_ms_to_ticks(500u));
                if (rx_rc == NX_NO_PACKET)
                {
                    ULONG state = 0u;
                    (void)nx_tcp_socket_info_get(&g_server_socket, NULL, NULL, NULL, NULL, NULL,
                                                 NULL, NULL, &state, NULL, NULL, NULL);
                    if (state != NX_TCP_ESTABLISHED)
                    {
                        break;
                    }
                    continue;
                }
                if (rx_rc != NX_SUCCESS)
                {
                    break;
                }

                /* 分块从链式 NX_PACKET 提取字节并喂给流式重组器，最后统一释放数据包。 */
                UCHAR chunk[64];
                ULONG offset = 0u;
                while (offset < pkt->nx_packet_length)
                {
                    ULONG copied = 0u;
                    UINT ext_rc =
                        nx_packet_data_extract_offset(pkt, offset, chunk, sizeof(chunk), &copied);
                    if (ext_rc != NX_SUCCESS || copied == 0u)
                    {
                        break;
                    }
                    parser_feed(&g_parser, chunk, (size_t)copied);
                    offset += copied;
                }
                EXAMPLE_CHECK(nx_packet_release(pkt));
                example_platform_heartbeat(g_parser.frames_parsed);
            }
        }

        (void)nx_tcp_socket_disconnect(&g_server_socket, example_ms_to_ticks(500u));
        EXAMPLE_CHECK(nx_tcp_server_socket_unaccept(&g_server_socket));
        UINT rc = nx_tcp_server_socket_relisten(&g_ip, FRAME_PORT, &g_server_socket);
        if (rc != NX_SUCCESS && rc != NX_CONNECTION_PENDING)
        {
            EXAMPLE_CHECK(rc);
        }
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_server_thread, "nx_tcp_seg", server_thread_entry, 0u, g_server_stack,
                            sizeof(g_server_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
