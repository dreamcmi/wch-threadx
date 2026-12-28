/**
 * SPDX-License-Identifier: Apache-2.0
 * @file descriptors.h
 * @brief 仅由 device.c 引入的设备、配置和字符串描述符。演示 VID/PID 不能用于量产。
 */
#ifndef WCH_USB_ECHO_DESCRIPTORS_H
#define WCH_USB_ECHO_DESCRIPTORS_H

#include "device.h"

/* 每个描述符占一行。USB 线上多字节字段为小端，数据端点由两种设备类共用。 */
/* clang-format off */
#define LE16(n) ((n) & 0xff), ((n) >> 8)
#define DATA_ENDPOINTS(packet)                                                   \
    7, UX_ENDPOINT_DESCRIPTOR_ITEM, DATA_OUT, UX_BULK_ENDPOINT, LE16(packet), 0, \
    7, UX_ENDPOINT_DESCRIPTOR_ITEM, DATA_IN,  UX_BULK_ENDPOINT, LE16(packet), 0

/* 演示设备 VID 1A86、PID FE0C。USBHS 另带限定符，支持两种速度。 */
#define DEVICE(cls, sub, revision, serial)                                        \
    18, 1, LE16(0x0200), cls, sub, 0, 64, LE16(0x1a86), LE16(0xfe0c),            \
    LE16(revision), 1, 2, serial, 1
#define QUALIFIER(cls, sub) 10, 6, LE16(0x0200), cls, sub, 0, 64, 1, 0

#ifdef WCH_USBX_H417
#define USB_MODEL "H417"
#define HS_BULK_DEVICE DEVICE(0, 0, 0x0201, 3)
#define HS_CDC_DEVICE  DEVICE(2, 2, 0x0200, 3)
#else
#define USB_MODEL "V317"
#define HS_BULK_DEVICE DEVICE(0, 0, 0x0101, 3)
#define HS_CDC_DEVICE  DEVICE(2, 2, 0x0100, 0)
#endif

static UCHAR languages[] = {0x09, 0x04};

#ifdef WCH_USBX_BULK
/* WinUSB 只使用接口 0，一对批量端点。 */
#define BULK_CONFIG(packet)                                        \
    9, 2, LE16(32), 1, 1, 0, 0x80, 50,                            \
    9, 4, 0, 0, 2, 0xff, 0, 0, 0,                                 \
    DATA_ENDPOINTS(packet)

#ifdef WCH_USBX_FS
static UCHAR full_speed[] = {DEVICE(0, 0, 0x0103, 3), BULK_CONFIG(64)};
#else
static UCHAR full_speed[] = {HS_BULK_DEVICE, QUALIFIER(0, 0), BULK_CONFIG(64)};
static UCHAR high_speed[] = {HS_BULK_DEVICE, QUALIFIER(0, 0), BULK_CONFIG(512)};
#endif

/* 字符串格式为语言、索引、字节数、内容。0xEE 的最后一字节是微软请求码。 */
static UCHAR strings[] =
    "\x09\x04\x01\x03" "WCH"
#ifdef WCH_USBX_FS
    "\x09\x04\x02\x11" USB_MODEL " USBX FS Bulk"
    "\x09\x04\x03\x0a" USB_MODEL "FS0103"
#elif defined(WCH_USBX_H417)
    "\x09\x04\x02\x0e" "H417 USBX Bulk"
    "\x09\x04\x03\x0a" "H417HS0201"
#else
    "\x09\x04\x02\x0e" "V317 USBX Bulk"
    "\x09\x04\x03\x0a" "V317UX0101"
#endif
    "\x00\x00\xee\x08" "MSFT100\x20";

#else
/* CDC ACM 通过 IAD 将通信接口 0 和数据接口 1 绑定到同一类实例。 */
#define CDC_CONFIG(packet, interval)                                 \
    9, 2, LE16(75), 2, 1, 0, 0x80, 50,           /* 配置 */           \
    8, 11, 0, 2, 2, 2, 1, 0,                     /* IAD */           \
    9, 4, 0, 0, 1, 2, 2, 1, 0,                   /* 通信接口 */       \
    5, 0x24, 0, LE16(0x0110),                    /* Header */        \
    5, 0x24, 1, 0, 1,                            /* Call Management */\
    4, 0x24, 2, 2,                               /* ACM */           \
    5, 0x24, 6, 0, 1,                            /* Union */         \
    7, 5, 0x83, UX_INTERRUPT_ENDPOINT, LE16(16), interval,           \
    9, 4, 1, 0, 2, 10, 0, 0, 0,                  /* 数据接口 */       \
    DATA_ENDPOINTS(packet)

#ifdef WCH_USBX_FS
static UCHAR full_speed[] = {DEVICE(2, 2, 0x0102, 3), CDC_CONFIG(64, 16)};
#else
static UCHAR full_speed[] = {HS_CDC_DEVICE, QUALIFIER(2, 2), CDC_CONFIG(64, 16)};
static UCHAR high_speed[] = {HS_CDC_DEVICE, QUALIFIER(2, 2), CDC_CONFIG(512, 8)};
#endif

static UCHAR strings[] =
    "\x09\x04\x01\x03" "WCH"
#ifdef WCH_USBX_FS
    "\x09\x04\x02\x10" USB_MODEL " USBX FS CDC"
    "\x09\x04\x03\x0a" USB_MODEL "FS0102";
#elif defined(WCH_USBX_H417)
    "\x09\x04\x02\x0e" "H417 USBX Echo"
    "\x09\x04\x03\x0a" "H417HS0200";
#else
    "\x09\x04\x02\x0e" "V317 USBX Echo";
#endif
#endif
/* clang-format on */

#endif
