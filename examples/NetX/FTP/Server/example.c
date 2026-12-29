/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo FTP Server 示例：对接 FileX RAM Disk 并演示自定义登录/登出鉴权回调。
 */
#include "nx_example_common.h"
#include "fx_api.h"
#include "nxd_ftp_server.h"

#define TAG "NX_FTP_SRV"

extern VOID _fx_ram_driver(FX_MEDIA *media_ptr);

#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 32)
#define FTP_SRV_STACK_SIZE 2048u
#define RAM_DISK_SECTORS 48u
#define RAM_DISK_SECTOR_SIZE 128u
#define RAM_MEDIA_BUF_SIZE 512u
#else
#define FTP_SRV_STACK_SIZE 4096u
#define RAM_DISK_SECTORS 64u
#define RAM_DISK_SECTOR_SIZE 256u
#define RAM_MEDIA_BUF_SIZE 1024u
#endif

static TX_THREAD g_app_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_app_stack[NX_EX_APP_STACK_SIZE];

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

static FX_MEDIA g_ram_disk;
static _Alignas(4) UCHAR g_ram_disk_mem[RAM_DISK_SECTORS * RAM_DISK_SECTOR_SIZE];
static _Alignas(4) UCHAR g_media_cache[RAM_MEDIA_BUF_SIZE];

static NX_FTP_SERVER g_ftp_server;
static EXAMPLE_STACK_ALIGN UCHAR g_ftp_srv_stack[FTP_SRV_STACK_SIZE];

static volatile ULONG g_login_count = 0u;

/** @brief 格式化并挂载静态 FileX RAM Disk，并创建示例文件 readme.txt。 */
static void setup_ram_disk(void)
{
    fx_system_initialize();
    EXAMPLE_CHECK(fx_media_format(&g_ram_disk, _fx_ram_driver, g_ram_disk_mem, g_media_cache,
                                  sizeof(g_media_cache), "WCH_FTP", 1u, 16u, 0u, RAM_DISK_SECTORS,
                                  RAM_DISK_SECTOR_SIZE, 1u, 1u, 1u));
    EXAMPLE_CHECK(fx_media_open(&g_ram_disk, "ram_ftp", _fx_ram_driver, g_ram_disk_mem,
                                g_media_cache, sizeof(g_media_cache)));

    static const CHAR text[] = "Welcome to WCH ThreadX NetX Duo FTP Server (RAM Disk)\r\n";
    FX_FILE file;
    EXAMPLE_CHECK(fx_file_create(&g_ram_disk, "readme.txt"));
    EXAMPLE_CHECK(fx_file_open(&g_ram_disk, &file, "readme.txt", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&file, (VOID *)(uintptr_t)text, (ULONG)(sizeof(text) - 1u)));
    EXAMPLE_CHECK(fx_file_close(&file));
}

/** @brief FTP 登录鉴权回调：仅限演示用途，允许 anonymous 或 wch/threadx 登录。 */
static UINT ftp_server_login(struct NX_FTP_SERVER_STRUCT *ftp_server_ptr, ULONG client_ip_address,
                             UINT client_port, CHAR *name, CHAR *password, CHAR *extra_info)
{
    EXAMPLE_UNUSED(ftp_server_ptr);
    EXAMPLE_UNUSED(extra_info);
    char ip_str[20];
    nx_example_format_ipv4(client_ip_address, ip_str, sizeof(ip_str));

    if (name != NX_NULL &&
        (strcmp(name, "anonymous") == 0 ||
         (strcmp(name, "wch") == 0 && password != NX_NULL && strcmp(password, "threadx") == 0)))
    {
        ++g_login_count;
        EXAMPLE_LOG_INFO(TAG, "FTP login OK user=%s from %s:%u", name, ip_str, client_port);
        return NX_SUCCESS;
    }

    EXAMPLE_LOG_WARN(TAG, "FTP login rejected user=%s from %s:%u", name ? name : "(null)", ip_str,
                     client_port);
    return NX_NOT_SUCCESSFUL;
}

/** @brief FTP 登出通知回调。 */
static UINT ftp_server_logout(struct NX_FTP_SERVER_STRUCT *ftp_server_ptr, ULONG client_ip_address,
                              UINT client_port, CHAR *name, CHAR *password, CHAR *extra_info)
{
    EXAMPLE_UNUSED(ftp_server_ptr);
    EXAMPLE_UNUSED(password);
    EXAMPLE_UNUSED(extra_info);
    char ip_str[20];
    nx_example_format_ipv4(client_ip_address, ip_str, sizeof(ip_str));
    EXAMPLE_LOG_INFO(TAG, "FTP logout user=%s from %s:%u", name ? name : "(null)", ip_str,
                     client_port);
    return NX_SUCCESS;
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char ip_str[20];

    setup_ram_disk();

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "ftp_srv_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "ftp_srv_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    EXAMPLE_CHECK(nx_ftp_server_create(&g_ftp_server, "wch_ftp_srv", &g_ip, &g_ram_disk,
                                       g_ftp_srv_stack, sizeof(g_ftp_srv_stack), &g_pool,
                                       ftp_server_login, ftp_server_logout));
    EXAMPLE_CHECK(nx_ftp_server_start(&g_ftp_server));

    nx_example_format_ipv4(NX_EX_LOCAL_IP, ip_str, sizeof(ip_str));
    EXAMPLE_LOG_INFO(TAG, "FTP server listening on %s:21 (user: anonymous or wch/threadx)", ip_str);

    ULONG cycle = 0u;
    for (;;)
    {
        (void)nx_example_link_poll(&g_ip, NULL);
        ++cycle;
        example_platform_heartbeat(cycle);
        if ((cycle % 150u) == 0u)
        {
            EXAMPLE_LOG_INFO(TAG, "ftp stats: conns=%lu logins=%lu tx=%lu B rx=%lu B",
                             g_ftp_server.nx_ftp_server_connection_requests, g_login_count,
                             g_ftp_server.nx_ftp_server_total_bytes_sent,
                             g_ftp_server.nx_ftp_server_total_bytes_received);
        }
        (void)tx_thread_sleep(example_ms_to_ticks(20u));
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_ftp_srv", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
