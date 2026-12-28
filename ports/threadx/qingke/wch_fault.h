/**
 * SPDX-License-Identifier: Apache-2.0
 * @file wch_fault.h
 * @brief 青稞单核与双核统一的故障码定义及可诊断停机接口（C 与预处理汇编共用）。
 */
#ifndef WCH_FAULT_H
#define WCH_FAULT_H

/** @name 板级、时钟与诊断外设故障码 (0x10..0x1F) */
#define WCH_FAULT_CLOCK 0x10
#define WCH_FAULT_CONSOLE 0x11
#define WCH_FAULT_USBHS_DMA 0x12 /**< 强制复位 USBHS 后仍未能关闭 DMA 或数据端点。 */
#define WCH_FAULT_USBFS_DMA 0x13 /**< 强制复位 USBFS 后仍未能关闭 DMA 或数据端点。 */
#define WCH_FAULT_RNG 0x14       /**< H417 硬件随机数超时或报错，停止生成 TLS 随机数。 */

/** @name 应用层 API 断言故障码 (0x20..0x3F)，具体状态码保存在 wch_fault_detail */
#define WCH_FAULT_APP_API 0x20

/** @name 双核 AMP 核间通信故障码 (0xA0..0xAF) */
#define WCH_FAULT_AMP_TIMEOUT 0xA1
#define WCH_FAULT_AMP_HEADER 0xA2
#define WCH_FAULT_AMP_SEQ 0xA3

/** @name 内核、端口、特权级与硬件异常故障码 (0xE0..0xFF) */
#define WCH_FAULT_KERNEL_EXIT 0xE0
#define WCH_FAULT_IRQ_STACK 0xE1
#define WCH_FAULT_USER_CSR 0xE2
#define WCH_FAULT_PMP 0xE3
#define WCH_FAULT_USER_TERM 0xE4
#define WCH_FAULT_THREAD_STACK 0xE6 /**< ThreadX 线程栈检查失败，附加值为 TX_THREAD 地址。 */
#define WCH_FAULT_HARDFAULT_M 0xEF
#define WCH_FAULT_HARDFAULT 0xF0

#ifndef __ASSEMBLER__
#include <stdint.h>

/** @brief 触发软件 panic 时的调用方返回地址（可用 addr2line 反查源码行号）。 */
extern volatile uint32_t wch_fault_caller;
/** @brief 附加诊断值（例如 WCH_FAULT_APP_API 对应的 ThreadX 返回状态码）。 */
extern volatile uint32_t wch_fault_detail;

/** @brief 关中断、保存故障现场并停机。适用于无附加细节的内核或底层错误。
 *  @param code 统一定义于 wch_fault.h 的故障码。 */
void wch_panic(unsigned code) __attribute__((noreturn));

/** @brief 关中断、保存故障码、调用方地址与附加状态值后停机。
 *  @param code   统一定义于 wch_fault.h 的故障码。
 *  @param detail 附加诊断信息（如 ThreadX API 返回值）。 */
void wch_panic_detail(unsigned code, uint32_t detail) __attribute__((noreturn));

/** @brief 可选板级/产品覆盖钩子。默认为空实现，进入死循环前在关中断状态下调用一次。
 *  @param code   本次停机的故障码。
 *  @param detail 本次停机的附加诊断信息。
 *  @details 产品固件可定义同名强符号，用于关闭危险外设、写入掉电记录或触发软复位。 */
void wch_panic_hook(unsigned code, uint32_t detail);
#endif
#endif
