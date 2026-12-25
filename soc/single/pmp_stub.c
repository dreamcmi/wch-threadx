/**
 * SPDX-License-Identifier: Apache-2.0
 * @file pmp_stub.c
 * @brief 关闭 WCH_PMP 或无硬件 PMP 芯片使用的空实现，不在主逻辑内混入条件编译。
 */
#include "user_mode.h"

void wch_pmp_setup(void)
{
}
