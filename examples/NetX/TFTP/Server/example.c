/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo TFTP Server 示例：启动 UDP 69 端口 TFTP 服务并挂载 FileX RAM Disk。
 */
#include "nx_example_common.h"
#include "fx_api.h"
#include "nxd_tftp_server.h"

#define TAG "NX_TFTP_SRV"

extern VOID _fx_ram_driver(FX_MEDIA *media_ptr);

#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 32)
#define TFTP_SRV_STACK_SIZE 1536u
#define RAM_DISK_SECTORS 48u
#define RAM_DISK_SECTOR_SIZE 128u
#define RAM_MEDIA_BUF_SIZE 512u
#else
#define TFTP_SRV_STACK_SIZE 3072u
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

static NX_TFTP_SERVER g_tftp_server;
static EXAMPLE_STACK_ALIGN UCHAR g_tftp_srv_stack[TFTP_SRV_STACK_SIZE];

/** @brief 格式化并挂载静态 FileX RAM Disk，并预置测试文件 boot.txt。 */
static void setup_ram_disk(void)
{
    fx_system_initialize();
    EXAMPLE_CHECK(fx_media_format(&g_ram_disk, _fx_ram_driver, g_ram_disk_mem, g_media_cache,
                                  sizeof(g_media_cache), "WCH_TFTP", 1u, 16u, 0u, RAM_DISK_SECTORS,
                                  RAM_DISK_SECTOR_SIZE, 1u, 1u, 1u));
    EXAMPLE_CHECK(fx_media_open(&g_ram_disk, "ram_tftp", _fx_ram_driver, g_ram_disk_mem,
                                g_media_cache, sizeof(g_media_cache)));

    static const CHAR text[] = "WCH ThreadX NetX Duo TFTP Server boot config sample.\r\n";
    FX_FILE file;
    EXAMPLE_CHECK(fx_file_create(&g_ram_disk, "boot.txt"));
    EXAMPLE_CHECK(fx_file_open(&g_ram_disk, &file, "boot.txt", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&file, (VOID *)(uintptr_t)text, (ULONG)(sizeof(text) - 1u)));
    EXAMPLE_CHECK(fx_file_close(&file));
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char ip_str[20];

    setup_ram_disk();

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "tftp_srv_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "tftp_srv_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_udp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    EXAMPLE_CHECK(nx_tftp_server_create(&g_tftp_server, "wch_tftp_srv", &g_ip, &g_ram_disk,
                                        g_tftp_srv_stack, sizeof(g_tftp_srv_stack), &g_pool));
    EXAMPLE_CHECK(nx_tftp_server_start(&g_tftp_server));

    nx_example_format_ipv4(NX_EX_LOCAL_IP, ip_str, sizeof(ip_str));
    EXAMPLE_LOG_INFO(TAG, "TFTP server listening on %s:69 (preset file: boot.txt)", ip_str);

    ULONG cycle = 0u;
    for (;;)
    {
        (void)nx_example_link_poll(&g_ip, NULL);
        ++cycle;
        example_platform_heartbeat(cycle);
        if ((cycle % 150u) == 0u)
        {
            EXAMPLE_LOG_INFO(TAG, "tftp stats: rd=%lu wr=%lu tx=%lu B rx=%lu B",
                             g_tftp_server.nx_tftp_server_open_for_read_requests,
                             g_tftp_server.nx_tftp_server_open_for_write_requests,
                             g_tftp_server.nx_tftp_server_total_bytes_sent,
                             g_tftp_server.nx_tftp_server_total_bytes_received);
        }
        (void)tx_thread_sleep(example_ms_to_ticks(20u));
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_tftp_srv", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
