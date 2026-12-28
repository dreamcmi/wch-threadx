/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_files.c
 * @brief DHCP 与文件服务示例。
 */
#include "netx_service.h"

#include "fx_api.h"
#include "nxd_dhcp_server.h"
#include "nxd_ftp_server.h"
#include "nxd_tftp_server.h"
#include <string.h>

extern VOID _fx_ram_driver(FX_MEDIA *media);
static NX_DHCP_SERVER dhcp;
static NX_FTP_SERVER ftp;
static NX_TFTP_SERVER tftp;
static FX_MEDIA ram;
static _Alignas(16) UCHAR disk[32768], cache[4096], dhcp_stack[8192], ftp_stack[8192],
    tftp_stack[8192];
static volatile struct
{
    ULONG status, started, discover, requests, logins, logouts;
} app_status;

/** @brief 限于直连演示，匿名会话只允许操作内存盘。 */
static UINT login(NX_FTP_SERVER *service, ULONG address, UINT port, CHAR *user, CHAR *password,
                  CHAR *extra)
{
    (void)service;
    (void)port;
    (void)password;
    (void)extra;
    if (address != WCH_NETX_PEER_IP || !user || strcmp(user, "anonymous"))
        return NX_NOT_SUCCESSFUL;
    ++app_status.logins;
    return NX_SUCCESS;
}

/** @brief 记录已关闭的会话，不保存登录信息。 */
static UINT logout(NX_FTP_SERVER *service, ULONG address, UINT port, CHAR *user, CHAR *password,
                   CHAR *extra)
{
    (void)service;
    (void)address;
    (void)port;
    (void)user;
    (void)password;
    (void)extra;
    ++app_status.logouts;
    return NX_SUCCESS;
}

/** @brief 在隔离网络上提供 DHCPv4 以及共享同一 FileX 介质的 FTP、TFTP 服务。 */
static UINT start_files(NX_IP *ip, NX_PACKET_POOL *pool)
{
    UINT count;
    fx_system_initialize();
    UINT status = fx_media_format(&ram, _fx_ram_driver, disk, cache, sizeof(cache), "H417", 1, 32,
                                  0, 64, 512, 1, 1, 1);
    if (status)
        return status;
    status = fx_media_open(&ram, "ram", _fx_ram_driver, disk, cache, sizeof(cache));
    if (status)
        return status;
    status = nx_ftp_server_create(&ftp, "ftp", ip, &ram, ftp_stack, sizeof(ftp_stack), pool, login,
                                  logout);
    if (status)
        goto close_disk;
    status = nx_tftp_server_create(&tftp, "tftp", ip, &ram, tftp_stack, sizeof(tftp_stack), pool);
    if (status)
        goto close_ftp;
    status = nx_dhcp_server_create(&dhcp, ip, dhcp_stack, sizeof(dhcp_stack), "dhcp", pool);
    if (status)
        goto close_tftp;
    status =
        nx_dhcp_create_server_ip_address_list(&dhcp, 0, WCH_NETX_PEER_IP, WCH_NETX_PEER_IP, &count);
    if (!status && count != 1)
        status = NX_INVALID_PARAMETERS;
    /* 直连网段用本机地址填充必填选项，不提供外网路由或 DNS 转发。 */
    if (!status)
        status = nx_dhcp_set_interface_network_parameters(&dhcp, 0, WCH_NETX_MASK, WCH_NETX_ADDRESS,
                                                          WCH_NETX_ADDRESS);
    if (!status)
        status = nx_ftp_server_start(&ftp);
    if (!status)
        status = nx_tftp_server_start(&tftp);
    if (!status)
        status = nx_dhcp_server_start(&dhcp);
    if (!status)
        return NX_SUCCESS;
    nx_dhcp_server_delete(&dhcp);
    nx_tftp_server_stop(&tftp);
    nx_ftp_server_stop(&ftp);
close_tftp:
    nx_tftp_server_delete(&tftp);
close_ftp:
    nx_ftp_server_delete(&ftp);
close_disk:
    fx_media_close(&ram);
    return status;
}

/** @brief 服务线程只管理启动和状态，协议线程分别处理请求。 */
void netx_service(NX_IP *ip, NX_PACKET_POOL *pool)
{
    if (!app_status.started)
    {
        app_status.status = start_files(ip, pool);
        if (app_status.status)
        {
            netx_service_log("files", app_status.status);
            return;
        }
        app_status.started = 1;
    }
    app_status.discover = dhcp.nx_dhcp_discoveries_received;
    app_status.requests = dhcp.nx_dhcp_requests_received;
    netx_service_log("leases", app_status.requests);
}
