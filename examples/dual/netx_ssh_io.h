/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_ssh_io.h
 * @brief 将单个 wolfSSH 会话的阻塞读写映射到 NetX Duo TCP 包。
 */
#ifndef WCH_NETX_SSH_IO_H
#define WCH_NETX_SSH_IO_H

#include "nx_api.h"
#include <wolfssh/ssh.h>
#include <wolfssh/error.h>
#include <string.h>

typedef struct
{
    NX_TCP_SOCKET *tcp;
    NX_PACKET_POOL *pool;
    NX_PACKET *pending;
    ULONG offset;
} ssh_io;

/** @brief wolfCrypt 的种子回调，只调用板级硬件随机数源。 */
int ssh_entropy(unsigned char *output, unsigned int size)
{
    while (size)
    {
        ULONG word = wch_netx_random();
        UINT n = size > sizeof(word) ? sizeof(word) : size;
        memcpy(output, &word, n);
        output += n;
        size -= n;
    }
    return 0;
}

/** @brief wolfSSH 可分多次读取同一个 TCP 包，退出会话时调用方回收余包。 */
static int ssh_recv(WOLFSSH *ssh, void *data, word32 length, void *ctx)
{
    (void)ssh;
    ssh_io *io = ctx;
    if (!io->pending)
    {
        NX_PACKET *packet;
        UINT rc = nx_tcp_socket_receive(io->tcp, &packet, 12 * NX_IP_PERIODIC_RATE);
        if (rc)
            return rc == NX_NO_PACKET ? WS_CBIO_ERR_TIMEOUT : WS_CBIO_ERR_CONN_CLOSE;
        io->pending = packet;
        io->offset = 0;
    }
    ULONG n;
    if (nx_packet_data_extract_offset(io->pending, io->offset, data, length, &n) || !n)
        return WS_CBIO_ERR_GENERAL;
    io->offset += n;
    if (io->offset == io->pending->nx_packet_length)
    {
        nx_packet_release(io->pending);
        io->pending = NX_NULL;
    }
    return (int)n;
}

/** @brief 发送成功时所有权交给 NetX，发送失败时本地释放。 */
static int ssh_send(WOLFSSH *ssh, void *data, word32 length, void *ctx)
{
    (void)ssh;
    ssh_io *io = ctx;
    NX_PACKET *p;
    if (nx_packet_allocate(io->pool, &p, NX_TCP_PACKET, NX_IP_PERIODIC_RATE))
        return WS_CBIO_ERR_GENERAL;
    if (nx_packet_data_append(p, data, length, io->pool, NX_IP_PERIODIC_RATE) ||
        nx_tcp_socket_send(io->tcp, p, 5 * NX_IP_PERIODIC_RATE))
    {
        nx_packet_release(p);
        return WS_CBIO_ERR_GENERAL;
    }
    return (int)length;
}
#endif
