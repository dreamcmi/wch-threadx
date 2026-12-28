/**
 * SPDX-License-Identifier: Apache-2.0
 * @file echo.c
 * @brief USBX 回显示例。两个线程按相同顺序循环使用 DMA 块，收发可以并行。
 */
#include "../example.h"
#include "config.h"
#include "device.h"

typedef struct
{
    _Alignas(4) UCHAR data[BLOCK_SIZE];
    ULONG length;
    ULONG session;
} EchoBlock;

#if defined(WCH_USBX_H417) && defined(WCH_USBX_HS)
/* V5F 的 USBHS 缓冲在 NOLOAD 段中。每次接收前先初始化长度和连接代次。 */
static EchoBlock blocks[BLOCKS] WCH_USBHS_DMA;
#else
static EchoBlock blocks[BLOCKS];
#endif
static TX_SEMAPHORE free_blocks, ready_blocks;
static TX_THREAD receiver, sender;
static _Alignas(16) UCHAR stack[RX_STACK], send_stack[TX_STACK];

/* 双口的第二套回显有独立计数器，由同一个 ThreadX 入口启动。 */
#if defined(WCH_USBX_DUAL) && defined(WCH_USBX_FS)
#define example_count usbfs_example_count
#endif
volatile ULONG example_count;

/** @brief 等待可回显的数据。超时时保留已收到的整包，断开后等待下一次配置。 */
static void receive_block(EchoBlock *block)
{
    for (;;)
    {
        block->session = usb_echo_wait_ready();
        block->length = 0;
        UINT status = usb_echo_read(block->data, sizeof(block->data), &block->length);
        if (status != UX_SUCCESS && status != UX_TRANSFER_TIMEOUT)
        {
            tx_thread_sleep(1);
            continue;
        }
        if (block->length)
            return;
    }
}

/** @brief USBX 启动时会休眠，因此等接收线程运行后才连接主机。 */
static void receive_entry(ULONG input)
{
    (void)input;
    usb_echo_start();
    for (UINT i = 0;; i = (i + 1) % BLOCKS)
    {
        example_check(tx_semaphore_get(&free_blocks, TX_WAIT_FOREVER));
        receive_block(&blocks[i]);
        example_check(tx_semaphore_put(&ready_blocks));
    }
}

/** @brief 写完成或连接失效后释放该块，旧连接的数据不会发给新连接。 */
static void send_entry(ULONG input)
{
    (void)input;
    for (UINT i = 0;; i = (i + 1) % BLOCKS)
    {
        example_check(tx_semaphore_get(&ready_blocks, TX_WAIT_FOREVER));
        EchoBlock *block = &blocks[i];
        ULONG sent = 0;
        if (usb_echo_is_current(block->session) &&
            usb_echo_write(block->data, block->length, &sent) == UX_SUCCESS)
        {
            example_count += sent;
        }
        example_check(tx_semaphore_put(&free_blocks));
    }
}

/** @brief 初始化一个端口的缓冲和线程。提交同步请求前，控制线程不得抢占并拆除端点。 */
static void start_echo(void)
{
    example_check(tx_semaphore_create(&free_blocks, "empty", BLOCKS));
    example_check(tx_semaphore_create(&ready_blocks, "ready", 0));
    example_check(tx_thread_create(&receiver, "receive", receive_entry, 0, stack, sizeof(stack),
                                   RX_PRIORITY, CONTROL_PRIORITY, TX_NO_TIME_SLICE, TX_AUTO_START));
    example_check(tx_thread_create(&sender, "send", send_entry, 0, send_stack, sizeof(send_stack),
                                   TX_PRIORITY, CONTROL_PRIORITY, TX_NO_TIME_SLICE, TX_AUTO_START));
}

#ifdef WCH_USBX_DUAL
/** @brief 双口镜像由主端口调用此函数启动 USBFS 实例。 */
void wch_usbfs_example_start(void);
#endif

#if defined(WCH_USBX_DUAL) && defined(WCH_USBX_FS)
void wch_usbfs_example_start(void)
{
    start_echo();
}
#else
void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;
    example_init();
    start_echo();
#ifdef WCH_USBX_DUAL
    wch_usbfs_example_start();
#endif
}
#endif
