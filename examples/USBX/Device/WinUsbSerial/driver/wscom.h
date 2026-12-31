/**
 * SPDX-License-Identifier: Apache-2.0
 * @file wscom.h
 * @brief Windows COM 扩展。用户态先包含 windows.h 和 winioctl.h。
 */
#pragma once

/* 普通串口程序无需调用。GET_CHANNEL 返回 ULONG 通道号，SET_BENCH 输入 ULONG 0 或 1。 */
#define IOCTL_WS_GET_CHANNEL                                                                       \
    CTL_CODE(FILE_DEVICE_SERIAL_PORT, 0x810, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_WS_SET_BENCH                                                                         \
    CTL_CODE(FILE_DEVICE_SERIAL_PORT, 0x811, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
