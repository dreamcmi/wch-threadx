/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_dispatch.c
 * @brief 网络管理与邮件示例。
 */
#include "netx_service.h"

#include "nx_auto_ip.h"
#include "nxd_telnet_server.h"
#include "nxd_smtp_client.h"
#include "nxd_pop3_client.h"
#include "nxd_snmp.h"
#include "nxd_bsd.h"
#include <string.h>

static NX_AUTO_IP automatic;
static NX_TELNET_SERVER terminal;
static NX_SNMP_AGENT agent;
static NX_SMTP_CLIENT smtp;
static NX_POP3_CLIENT pop;
static _Alignas(16) UCHAR auto_stack[4096], term_stack[6144], agent_stack[8192];
static _Alignas(16) CHAR bsd_stack[6144];
static NXD_ADDRESS other = {.nxd_ip_version = NX_IP_VERSION_V4,
                            .nxd_ip_address.v4 = IP_ADDRESS(169, 254, 41, 8)};
static volatile struct
{
    ULONG address, setup, stage, logins, echoes, queries, datagrams, smtp, pop, mail_bytes, rounds;
} app_status;

/** @brief 记录 Telnet 演示连接。 */
static void connected(NX_TELNET_SERVER *server, UINT index)
{
    (void)server;
    (void)index;
    ++app_status.logins;
}

/** @brief 只回显文本，不解释指令。 */
static void text_received(NX_TELNET_SERVER *server, UINT index, NX_PACKET *packet)
{
    if (nx_telnet_server_packet_send(server, index, packet, NX_IP_PERIODIC_RATE))
        nx_packet_release(packet);
    else
        ++app_status.echoes;
}
static void disconnected(NX_TELNET_SERVER *server, UINT index)
{
    (void)server;
    (void)index;
}

/** @brief 限本地演示的公开只读 community，拒绝 SET。 */
static UINT community(NX_SNMP_AGENT *a, UCHAR *name)
{
    (void)a;
    return name && !strcmp((CHAR *)name, "public") ? NX_SUCCESS : NX_SNMP_ERROR_NOACCESS;
}

/** @brief 唯一的只读对象为 sysDescr.0。 */
static UINT description(NX_SNMP_AGENT *a, UCHAR *oid, NX_SNMP_OBJECT_DATA *value)
{
    (void)a;
    if (strcmp((CHAR *)oid, "1.3.6.1.2.1.1.1.0"))
        return NX_SNMP_ERROR_NOSUCHNAME;
    ++app_status.queries;
    return nx_snmp_object_string_get("CH32H417", value);
}
static UINT following(NX_SNMP_AGENT *a, UCHAR *oid, NX_SNMP_OBJECT_DATA *value)
{
    (void)a;
    (void)oid;
    (void)value;
    return NX_SNMP_ERROR_NOSUCHNAME;
}
static UINT readonly(NX_SNMP_AGENT *a, UCHAR *oid, NX_SNMP_OBJECT_DATA *value)
{
    (void)a;
    (void)oid;
    (void)value;
    return NX_SNMP_ERROR_READONLY;
}

/** @brief 先由 AutoIP 探查链路本地地址，再启动管理服务。 */
static UINT start_management(NX_IP *ip, NX_PACKET_POOL *pool)
{
    app_status.stage = 1;
    UINT rc = nx_ip_address_set(ip, 0, 0);
    if (!rc)
        rc = nx_auto_ip_create(&automatic, "auto", ip, auto_stack, sizeof(auto_stack), 6);
    if (!rc)
        rc = nx_auto_ip_start(&automatic, IP_ADDRESS(169, 254, 41, 7));
    if (rc)
        return rc;
    ULONG flags, addr;
    app_status.stage = 2;
    rc = nx_ip_status_check(ip, NX_IP_ADDRESS_RESOLVED, &flags, 30 * NX_IP_PERIODIC_RATE);
    if (!rc)
        rc = nx_auto_ip_get_address(&automatic, &addr);
    if (rc)
        return rc;
    app_status.address = addr;
    app_status.stage = 3;
    rc = nx_telnet_server_create(&terminal, "echo", ip, term_stack, sizeof(term_stack), connected,
                                 text_received, disconnected);
    if (!rc)
        rc = nx_telnet_server_start(&terminal);
    if (rc)
        return rc;
    app_status.stage = 4;
    rc = nx_snmp_agent_create(&agent, "agent", ip, agent_stack, sizeof(agent_stack), pool,
                              community, description, following, readonly);
    if (!rc)
        rc = nx_snmp_agent_public_string_set(&agent, (UCHAR *)"public");
    if (!rc)
        rc = nx_snmp_agent_version_set(&agent, 1, 1, 0);
    if (!rc)
        rc = nx_snmp_agent_start(&agent);
    if (rc)
        return rc;
    app_status.stage = 5;
    if (nx_bsd_initialize(ip, pool, bsd_stack, sizeof(bsd_stack), 7))
        return NX_NOT_SUCCESSFUL;
    return NX_SUCCESS;
}

/** @brief 向隔离链路中的 SMTP 接收端发送一条本地状态。 */
static UINT post(NX_IP *ip, NX_PACKET_POOL *pool)
{
    static CHAR body[] = "H417 online";
    UINT rc = nxd_smtp_client_create(&smtp, ip, pool, "", "", "h417@board.invalid", "board.invalid",
                                     NX_SMTP_CLIENT_AUTH_NONE, &other, 25);
    if (rc)
        return rc;
    rc = nx_smtp_mail_send(&smtp, "h563@board.invalid", NX_SMTP_MAIL_PRIORITY_NORMAL, "NetX", body,
                           sizeof(body) - 1);
    nx_smtp_client_delete(&smtp);
    return rc;
}

/** @brief 从板间演示信箱读取一封信，逐段释放所有包。 */
static UINT collect(NX_IP *ip, NX_PACKET_POOL *pool)
{
    UINT rc = nxd_pop3_client_create(&pop, NX_FALSE, ip, pool, &other, 110, "h417", "demo");
    if (rc)
        return rc;
    UINT count = 0, done = 0;
    ULONG size = 0, total = 0;
    UCHAR message[1024];
    rc = nx_pop3_client_mail_items_get(&pop, &count, &size);
    if (!rc && !count)
        rc = NX_NO_PACKET;
    if (!rc)
        rc = nx_pop3_client_mail_item_get(&pop, 1, &size);
    while (!rc && !done)
    {
        NX_PACKET *p = NX_NULL;
        ULONG n = 0;
        rc = nx_pop3_client_mail_item_message_get(&pop, &p, &n, &done);
        if (!rc && p)
        {
            ULONG copied = 0;
            if (n > sizeof(message) - total ||
                nx_packet_data_extract_offset(p, 0, message + total, n, &copied) || copied != n)
                rc = NX_SIZE_ERROR;
            total += copied;
            nx_packet_release(p);
        }
    }
    app_status.mail_bytes = total;
    /* 响应可分包，允许邮件头和 POP3 终止行存在。 */
    static const CHAR expected[] = "H417 online";
    UINT found = 0;
    for (ULONG i = 0; i + sizeof(expected) - 1 <= total; ++i)
        if (!memcmp(message + i, expected, sizeof(expected) - 1))
            found = 1;
    if (!rc)
        rc = nx_pop3_client_quit(&pop);
    if (!rc && !found)
        rc = NX_INVALID_PACKET;
    nx_pop3_client_delete(&pop);
    return rc;
}

/** @brief 独立 BSD UDP 回显，按有限等待周期穿插邮件收发。 */
void netx_service(NX_IP *ip, NX_PACKET_POOL *pool)
{
    static INT fd = -1;
    static UINT started;
    if (!started)
    {
        started = 1;
        app_status.setup = start_management(ip, pool);
        if (app_status.setup)
        {
            netx_service_log("management", app_status.setup);
            return;
        }
        fd = nx_bsd_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        struct nx_bsd_sockaddr_in local = {0};
        local.sin_family = AF_INET;
        local.sin_port = htons(7417);
        if (fd < 0 || nx_bsd_bind(fd, (struct nx_bsd_sockaddr *)&local, sizeof(local)))
        {
            if (fd >= 0)
                nx_bsd_soc_close(fd);
            fd = -1;
            app_status.setup = NX_NOT_SUCCESSFUL;
        }
    }
    if (fd < 0)
        return;
    app_status.stage = 6;
    app_status.smtp = post(ip, pool);
    app_status.stage = 7;
    app_status.pop = collect(ip, pool);
    ++app_status.rounds;
    app_status.stage = 8;
    ULONG start = tx_time_get();
    while (tx_time_get() - start < 8 * NX_IP_PERIODIC_RATE && netx_service_link_up())
    {
        struct nx_bsd_sockaddr_in source;
        INT length = sizeof(source);
        CHAR data[512];
        INT n = nx_bsd_recvfrom(fd, data, sizeof(data), MSG_DONTWAIT,
                                (struct nx_bsd_sockaddr *)&source, &length);
        if (n > 0 && nx_bsd_sendto(fd, data, n, 0, (struct nx_bsd_sockaddr *)&source, length) == n)
            ++app_status.datagrams;
        tx_thread_sleep(NX_IP_PERIODIC_RATE / 50);
    }
}
