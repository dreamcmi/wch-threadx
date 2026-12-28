/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_ssh.c
 * @brief SSH 和 SFTP示例。
 */
#include "netx_service.h"

#include "netx_random.h"
#include "netx_ssh_io.h"
#include "ssh_client.h"
#include <wolfssh/wolfsftp.h>

static NX_TCP_SOCKET socket_ssh;
static WOLFSSH_CTX *context;
static volatile struct
{
    ULONG setup, rounds, connections, verified, stage, echo, transfer, written, read;
    INT error;
} app_status;

/** @brief 只信任本次生成的 SSH 主机公钥，禁止首次连接自动信任。 */
static int verify_host(const byte *key, word32 size, void *ctx)
{
    (void)ctx;
    if (!key || size != sizeof(host_key) || memcmp(key, host_key, size))
        return -1;
    ++app_status.verified;
    return 0;
}

/** @brief 仅向通过主机公钥检查的演示对端提供临时口令。 */
static int authenticate(byte type, WS_UserAuthData *data, void *ctx)
{
    (void)ctx;
    if (type != WOLFSSH_USERAUTH_PASSWORD)
        return WOLFSSH_USERAUTH_FAILURE;
    data->sf.password.password = demo_password;
    data->sf.password.passwordSz = sizeof(demo_password) - 1;
    return WOLFSSH_USERAUTH_SUCCESS;
}

/** @brief 打开一个固定用途的 SSH 子系统，支持 TCP 分段返回。 */
static int exchange(WOLFSSH *ssh)
{
    byte text[] = "NetX H417";
    byte echo[sizeof(text) - 1];
    int rc = wolfSSH_SetChannelType(ssh, WOLFSSH_SESSION_SUBSYSTEM, (byte *)"echo", 4);
    if (!rc)
        rc = wolfSSH_connect(ssh);
    if (rc)
        return rc;
    ++app_status.connections;
    app_status.stage = 3;
    rc = wolfSSH_stream_send(ssh, text, sizeof(echo));
    if (rc != (int)sizeof(echo))
        return WS_FATAL_ERROR;
    word32 n = 0;
    while (n < sizeof(echo))
    {
        rc = wolfSSH_stream_read(ssh, echo + n, sizeof(echo) - n);
        if (rc <= 0)
            return WS_FATAL_ERROR;
        n += (word32)rc;
    }
    return memcmp(text, echo, n) ? WS_FATAL_ERROR : WS_SUCCESS;
}

/** @brief 使用 SFTP v3 写入远端内存文件，关闭后重新打开并逐字节校验。 */
static int file_io(WOLFSSH *ssh)
{
    byte data[513], readback[513], handle[64];
    char path[] = "/h417.bin";
    word32 length = sizeof(handle), offset[2] = {0};
    WS_SFTP_FILEATRB attributes = {0};
    for (UINT i = 0; i < sizeof(data); i++)
        data[i] = (byte)(i + app_status.rounds);
    int rc = wolfSSH_SFTP_connect(ssh);
    if (rc)
        return rc;
    ++app_status.connections;
    app_status.stage = 5;
    rc = wolfSSH_SFTP_Open(ssh, path, WOLFSSH_FXF_WRITE | WOLFSSH_FXF_CREAT | WOLFSSH_FXF_TRUNC,
                           &attributes, handle, &length);
    if (rc)
        return rc;
    rc = wolfSSH_SFTP_SendWritePacket(ssh, handle, length, offset, data, sizeof(data));
    if (rc != (int)sizeof(data))
        return WS_FATAL_ERROR;
    app_status.written = (ULONG)rc;
    rc = wolfSSH_SFTP_Close(ssh, handle, length);
    if (rc)
        return rc;
    app_status.stage = 6;
    length = sizeof(handle);
    rc = wolfSSH_SFTP_Open(ssh, path, WOLFSSH_FXF_READ, &attributes, handle, &length);
    if (rc)
        return rc;
    rc = wolfSSH_SFTP_SendReadPacket(ssh, handle, length, offset, readback, sizeof(readback));
    if (rc != (int)sizeof(data) || memcmp(readback, data, sizeof(data)))
        return WS_FATAL_ERROR;
    app_status.read = (ULONG)rc;
    return wolfSSH_SFTP_Close(ssh, handle, length);
}

/** @brief 每个子系统独占一条 SSH 连接，失败时销毁所有本次会话的缓冲区。 */
static int run_channel(NX_PACKET_POOL *pool, UINT files)
{
    ssh_io io = {&socket_ssh, pool, NX_NULL, 0};
    int rc = (int)nx_tcp_client_socket_bind(&socket_ssh, NX_ANY_PORT, NX_IP_PERIODIC_RATE);
    if (rc)
        return rc;
    rc = (int)nx_tcp_client_socket_connect(&socket_ssh, IP_ADDRESS(192, 168, 41, 8), 22,
                                           5 * NX_IP_PERIODIC_RATE);
    if (!rc)
    {
        WOLFSSH *ssh = wolfSSH_new(context);
        if (ssh)
        {
            wolfSSH_SetIOReadCtx(ssh, &io);
            wolfSSH_SetIOWriteCtx(ssh, &io);
            rc = wolfSSH_SetUsername(ssh, "h417");
            app_status.stage = files ? 4 : 2;
            if (!rc)
                rc = files ? file_io(ssh) : exchange(ssh);
            if (rc)
                app_status.error = wolfSSH_get_error(ssh);
            else
                wolfSSH_shutdown(ssh);
            wolfSSH_free(ssh);
        }
        else
            rc = WS_MEMORY_E;
        if (io.pending)
            nx_packet_release(io.pending);
        nx_tcp_socket_disconnect(&socket_ssh, NX_IP_PERIODIC_RATE);
    }
    nx_tcp_client_socket_unbind(&socket_ssh);
    return rc;
}

/** @brief 交替运行 SSH 回显和 SFTP，wolfCrypt 只在本线程内调用。 */
void netx_service(NX_IP *ip, NX_PACKET_POOL *pool)
{
    if (!context)
    {
        app_status.stage = 1;
        if (wolfSSH_Init() != WS_SUCCESS)
            return;
        context = wolfSSH_CTX_new(WOLFSSH_ENDPOINT_CLIENT, NULL);
        if (!context)
            return;
        wolfSSH_CTX_SetPublicKeyCheck(context, verify_host);
        wolfSSH_SetUserAuth(context, authenticate);
        wolfSSH_SetIORecv(context, ssh_recv);
        wolfSSH_SetIOSend(context, ssh_send);
        app_status.setup = nx_tcp_socket_create(ip, &socket_ssh, "SSH", NX_IP_NORMAL,
                                                NX_DONT_FRAGMENT, 64, 8192, NX_NULL, NX_NULL);
        if (app_status.setup)
        {
            wolfSSH_CTX_free(context);
            context = NULL;
            return;
        }
    }
    app_status.echo = (ULONG)run_channel(pool, 0);
    app_status.transfer = (ULONG)run_channel(pool, 1);
    ++app_status.rounds;
    netx_service_log("SSH", app_status.transfer);
    tx_thread_sleep(3 * NX_IP_PERIODIC_RATE);
}
