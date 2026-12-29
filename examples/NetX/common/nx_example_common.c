/**
 * SPDX-License-Identifier: Apache-2.0
 * @file nx_example_common.c
 * @brief NetX Duo 示例公共辅助函数实现（双驱动封装、链路轮询与地址格式化）。
 */
#include "nx_example_common.h"

#ifndef NX_CRYPTO_STANDALONE_ENABLE

#ifdef WCH_NETX_USE_RAM_DRIVER
VOID (*const nx_example_driver_entry)(NX_IP_DRIVER *driver_req_ptr) = _nx_ram_network_driver;
#else
VOID (*const nx_example_driver_entry)(NX_IP_DRIVER *driver_req_ptr) = wch_netx_driver;
#endif

/** @brief 向缓冲区追加 0~255 的十进制数字。 */
static size_t append_u8_dec(char *buf, size_t size, size_t pos, unsigned val)
{
    char tmp[3];
    size_t n = 0u;
    if (val == 0u)
    {
        tmp[n++] = '0';
    }
    else
    {
        while (val != 0u && n < sizeof(tmp))
        {
            tmp[n++] = (char)('0' + (val % 10u));
            val /= 10u;
        }
    }
    while (n > 0u && pos + 1u < size)
    {
        buf[pos++] = tmp[--n];
    }
    return pos;
}

void nx_example_format_ipv4(ULONG ip, char *buf, size_t size)
{
    if (buf == NULL || size == 0u)
    {
        return;
    }
    size_t pos = 0u;
    for (unsigned shift = 24u;; shift -= 8u)
    {
        pos = append_u8_dec(buf, size, pos, (unsigned)((ip >> shift) & 0xFFu));
        if (shift == 0u)
        {
            break;
        }
        if (pos + 1u < size)
        {
            buf[pos++] = '.';
        }
    }
    buf[pos] = '\0';
}

void nx_example_format_mac(ULONG msw, ULONG lsw, char *buf, size_t size)
{
    static const char hex[] = "0123456789abcdef";
    if (buf == NULL || size == 0u)
    {
        return;
    }
    UCHAR mac[6];
    mac[0] = (UCHAR)((msw >> 8) & 0xFFu);
    mac[1] = (UCHAR)(msw & 0xFFu);
    mac[2] = (UCHAR)((lsw >> 24) & 0xFFu);
    mac[3] = (UCHAR)((lsw >> 16) & 0xFFu);
    mac[4] = (UCHAR)((lsw >> 8) & 0xFFu);
    mac[5] = (UCHAR)(lsw & 0xFFu);

    size_t pos = 0u;
    for (size_t i = 0u; i < 6u; ++i)
    {
        if (pos + 2u < size)
        {
            buf[pos++] = hex[(mac[i] >> 4) & 0x0Fu];
            buf[pos++] = hex[mac[i] & 0x0Fu];
        }
        if (i < 5u && pos + 1u < size)
        {
            buf[pos++] = ':';
        }
    }
    buf[pos] = '\0';
}

const char *nx_example_status_str(UINT status)
{
    switch (status)
    {
    case NX_SUCCESS:
        return "NX_SUCCESS";
    case NX_NO_PACKET:
        return "NX_NO_PACKET";
    case NX_UNDERFLOW:
        return "NX_UNDERFLOW";
    case NX_OVERFLOW:
        return "NX_OVERFLOW";
    case NX_NO_MAPPING:
        return "NX_NO_MAPPING";
    case NX_DELETED:
        return "NX_DELETED";
    case NX_POOL_ERROR:
        return "NX_POOL_ERROR";
    case NX_PTR_ERROR:
        return "NX_PTR_ERROR";
    case NX_WAIT_ERROR:
        return "NX_WAIT_ERROR";
    case NX_SIZE_ERROR:
        return "NX_SIZE_ERROR";
    case NX_OPTION_ERROR:
        return "NX_OPTION_ERROR";
    case NX_NOT_ENABLED:
        return "NX_NOT_ENABLED";
    case NX_NOT_BOUND:
        return "NX_NOT_BOUND";
    case NX_ALREADY_BOUND:
        return "NX_ALREADY_BOUND";
    case NX_NOT_CONNECTED:
        return "NX_NOT_CONNECTED";
    case NX_IN_PROGRESS:
        return "NX_IN_PROGRESS";
    case NX_NOT_SUCCESSFUL:
        return "NX_NOT_SUCCESSFUL";
    case NX_NO_RESPONSE:
        return "NX_NO_RESPONSE";
    case NX_CONNECTION_PENDING:
        return "NX_CONNECTION_PENDING";
    case NX_NOT_CLOSED:
        return "NX_NOT_CLOSED";
    case NX_WAIT_ABORTED:
        return "NX_WAIT_ABORTED";
    default:
        return "NX_OTHER";
    }
}

UINT nx_example_link_poll(NX_IP *ip, ULONG *link_up)
{
    if (ip == NX_NULL)
    {
        return NX_PTR_ERROR;
    }

#ifdef WCH_NETX_USE_RAM_DRIVER
    ULONG actual = 0u;
    UINT status = nx_ip_status_check(ip, NX_IP_LINK_ENABLED, &actual, NX_NO_WAIT);
    if (link_up != NULL)
    {
        *link_up = (actual & NX_IP_LINK_ENABLED) ? NX_TRUE : NX_FALSE;
    }
    return (status == NX_NOT_SUCCESSFUL) ? NX_SUCCESS : status;
#else
    ULONG link = 0u;
    UINT status = nx_ip_driver_direct_command(ip, WCH_NETX_POLL, &link);
    if (link_up != NULL)
    {
        *link_up = link;
    }
    return status;
#endif
}

UINT nx_example_wait_link_up(NX_IP *ip, ULONG timeout_ticks)
{
    if (ip == NX_NULL)
    {
        return NX_PTR_ERROR;
    }

    ULONG start = tx_time_get();
    ULONG poll_ticks = example_ms_to_ticks(10u);
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        UINT status = nx_example_link_poll(ip, &link_up);
        if (status != NX_SUCCESS)
        {
            return status;
        }
        if (link_up != NX_FALSE)
        {
            return NX_SUCCESS;
        }
        if (timeout_ticks != NX_WAIT_FOREVER &&
            example_timeout_expired(start, tx_time_get(), timeout_ticks))
        {
            return NX_NOT_ENABLED;
        }
        (void)tx_thread_sleep(poll_ticks);
    }
}

UINT nx_example_configure_dual_pool(NX_IP *ip, NX_PACKET_POOL *main_pool, NX_PACKET_POOL *ctrl_pool,
                                    VOID *ctrl_mem, ULONG ctrl_mem_size)
{
#if defined(NX_ENABLE_LOW_WATERMARK)
    UINT status = nx_packet_pool_low_watermark_set(main_pool, NX_EX_LOW_WATERMARK);
    if (status != NX_SUCCESS)
    {
        return status;
    }
#else
    EXAMPLE_UNUSED(main_pool);
#endif

#if defined(NX_ENABLE_DUAL_PACKET_POOL)
    UINT aux_status = nx_packet_pool_create(ctrl_pool, "nx_ctrl_pool", NX_EX_CTRL_PAYLOAD, ctrl_mem,
                                            ctrl_mem_size);
    if (aux_status != NX_SUCCESS)
    {
        return aux_status;
    }
    return nx_ip_auxiliary_packet_pool_set(ip, ctrl_pool);
#else
    EXAMPLE_UNUSED(ip);
    EXAMPLE_UNUSED(ctrl_pool);
    EXAMPLE_UNUSED(ctrl_mem);
    EXAMPLE_UNUSED(ctrl_mem_size);
    return NX_SUCCESS;
#endif
}

#endif /* !NX_CRYPTO_STANDALONE_ENABLE */
