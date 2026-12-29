/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example_log.c
 * @brief 轻量级无堆、可裁剪格式化日志与十六进制转储实现。
 */
#include "example_log.h"
#include "example_platform.h"
#include "tx_api.h"
#include <stdarg.h>
#include <stdint.h>

/** @brief 输出无符号整数，支持十进制与十六进制及最小宽度零填充。 */
static void put_unsigned(ULONG value, unsigned base, int width, int zero_pad, int uppercase)
{
    static const char digits_lo[] = "0123456789abcdef";
    static const char digits_hi[] = "0123456789ABCDEF";
    const char *digits = uppercase ? digits_hi : digits_lo;
    char buf[16];
    int len = 0;

    if (value == 0u)
    {
        buf[len++] = '0';
    }
    else
    {
        while (value != 0u && len < (int)sizeof(buf))
        {
            buf[len++] = digits[value % base];
            value /= base;
        }
    }

    char pad = zero_pad ? '0' : ' ';
    while (len < width)
    {
        example_platform_putc(pad);
        --width;
    }
    while (len > 0)
    {
        example_platform_putc(buf[--len]);
    }
}

/** @brief 输出有符号十进制整数。 */
static void put_signed(LONG value, int width, int zero_pad)
{
    ULONG mag;
    if (value < 0)
    {
        example_platform_putc('-');
        if (width > 0)
        {
            --width;
        }
        /* 先转为无符号再取反，避免 LONG_MIN 直接取负触发有符号溢出。 */
        mag = (ULONG)(-(value + 1)) + 1u;
    }
    else
    {
        mag = (ULONG)value;
    }
    put_unsigned(mag, 10u, width, zero_pad, 0);
}

/** @brief 精简 vprintf 格式化输出核心。 */
static void vput_formatted(const char *fmt, va_list args)
{
    while (*fmt != '\0')
    {
        if (*fmt != '%')
        {
            example_platform_putc(*fmt++);
            continue;
        }
        ++fmt;

        int zero_pad = 0;
        int width = 0;
        int is_long = 0;

        if (*fmt == '0')
        {
            zero_pad = 1;
            ++fmt;
        }
        while (*fmt >= '0' && *fmt <= '9')
        {
            width = width * 10 + (*fmt - '0');
            ++fmt;
        }
        if (*fmt == 'l')
        {
            is_long = 1;
            ++fmt;
        }

        switch (*fmt)
        {
        case 's':
        {
            const char *s = va_arg(args, const char *);
            example_platform_puts(s ? s : "(null)");
            break;
        }
        case 'c':
            example_platform_putc((char)va_arg(args, int));
            break;
        case 'd':
        case 'i':
            put_signed(is_long ? va_arg(args, LONG) : (LONG)va_arg(args, int), width, zero_pad);
            break;
        case 'u':
            put_unsigned(is_long ? va_arg(args, ULONG) : (ULONG)va_arg(args, unsigned), 10u, width,
                         zero_pad, 0);
            break;
        case 'x':
            put_unsigned(is_long ? va_arg(args, ULONG) : (ULONG)va_arg(args, unsigned), 16u, width,
                         zero_pad, 0);
            break;
        case 'X':
            put_unsigned(is_long ? va_arg(args, ULONG) : (ULONG)va_arg(args, unsigned), 16u, width,
                         zero_pad, 1);
            break;
        case 'p':
            example_platform_puts("0x");
            put_unsigned((ULONG)(uintptr_t)va_arg(args, const void *), 16u, 8, 1, 0);
            break;
        case '%':
            example_platform_putc('%');
            break;
        case '\0':
            return;
        default:
            example_platform_putc('%');
            example_platform_putc(*fmt);
            break;
        }
        ++fmt;
    }
}

void example_log_write(const char *level, const char *tag, const char *fmt, ...)
{
    ULONG tick = tx_time_get();
    example_platform_putc('[');
    put_unsigned(tick, 10u, 8, 1, 0);
    example_platform_puts("][");
    example_platform_puts(level ? level : "I");
    example_platform_puts("][");
    example_platform_puts(tag ? tag : "EX");
    example_platform_puts("] ");

    va_list args;
    va_start(args, fmt);
    if (fmt != NULL)
    {
        vput_formatted(fmt, args);
    }
    va_end(args);

    example_platform_puts("\r\n");
}

void example_log_hex(const char *tag, const void *data, size_t len)
{
    const uint8_t *bytes = (const uint8_t *)data;
    if (bytes == NULL || len == 0u)
    {
        example_log_write("I", tag, "(empty)");
        return;
    }

    for (size_t offset = 0u; offset < len; offset += 16u)
    {
        example_platform_puts("[");
        example_platform_puts(tag ? tag : "HEX");
        example_platform_puts("] ");
        put_unsigned((ULONG)offset, 16u, 4, 1, 0);
        example_platform_puts(": ");

        size_t chunk = (len - offset < 16u) ? (len - offset) : 16u;
        for (size_t i = 0u; i < chunk; ++i)
        {
            put_unsigned(bytes[offset + i], 16u, 2, 1, 1);
            example_platform_putc(' ');
        }
        example_platform_puts("\r\n");
    }
}
