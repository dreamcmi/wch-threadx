/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example_platform.c
 * @brief 平台无关层的全局状态与默认弱实现，便于移植到新平台时按需覆盖。
 */
#include "example_common.h"

static void *g_unused_memory = TX_NULL;
volatile ULONG example_count = 0u;

void example_platform_set_unused_memory(void *ptr)
{
    g_unused_memory = ptr;
}

void *example_platform_unused_memory(void)
{
    return g_unused_memory;
}

__attribute__((weak)) void example_platform_init(void)
{
}

__attribute__((weak)) void example_platform_puts(const char *str)
{
    if (str == NULL)
    {
        return;
    }
    while (*str != '\0')
    {
        example_platform_putc(*str++);
    }
}

__attribute__((weak)) void example_platform_heartbeat(ULONG value)
{
    example_count = value;
}

__attribute__((weak)) UINT example_platform_irq_register(example_irq_handler_t handler)
{
    EXAMPLE_UNUSED(handler);
    return TX_FEATURE_NOT_ENABLED;
}

__attribute__((weak)) void example_platform_irq_trigger(void)
{
}

__attribute__((weak)) void example_platform_irq_disable(void)
{
}
