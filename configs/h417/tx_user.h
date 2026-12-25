/**
 * SPDX-License-Identifier: Apache-2.0
 * @file tx_user.h
 * @brief H417 的两个调度器共用配置，各镜像独立分配内核对象。
 */
#ifndef WCH_TX_USER_H
#define WCH_TX_USER_H
#define TX_TIMER_TICKS_PER_SECOND 1000UL
#define TX_TIMER_THREAD_STACK_SIZE 2048
#define TX_ENABLE_STACK_CHECKING
#endif
