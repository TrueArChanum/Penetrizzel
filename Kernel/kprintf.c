
// kprintf.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include <stdarg.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#include "kprintf.h"
#include "console.h"

// WARNING: kprintf() requires console_init() to have completed first.

static void kprintf_putchar(char c)
{
    console_putchar(c);
}

static void kprintf_string(const char *text)
{
    if (text == NULL)   text = "(NULL)";

    while (*text)
        kprintf_putchar(*text++);
}

static void kprintf_unsigned(
    uint32_t value,
    uint32_t base,
    uint32_t width,
    bool zero_pad,
    bool uppercase
)
{
    char buffer[32];

    uint32_t i = 0;
    uint32_t length;

    static const char digits_lower[] = "0123456789abcdef";
    static const char digits_upper[] = "0123456789ABCDEF";

    const char *digits = uppercase ? digits_upper : digits_lower;

    // Convert number into reverse order.
    if (value == 0)
    {
        buffer[i++] = '0';
    }
    else
    {
        while (value != 0)
        {
            buffer[i++] = digits[value % base];
            value /= base;
        }
    }
    // Current number of digits.
    length = i;

    // Padding
    while (length < width)
    {
        kprintf_putchar(zero_pad ? '0' : ' ');
        --width;
    }

    // Print digits in correct order.
    while (i > 0)
    {
        kprintf_putchar(buffer[--i]);
    }
}

// TODO implement 64-bit handling (it's a 32-bit OS; but just to be safe.)
void kprintf_hex64(uint64_t value)
{
    uint32_t high = (uint32_t)(value >> 32);
    uint32_t low  = (uint32_t)value;

    kprintf_unsigned(high, 16, 8, true, false);
    kprintf_unsigned(low,  16, 8, true, false);
}

static void kprintf_signed(int32_t value)
{
    if (value < 0)
    {
        kprintf_putchar('-');

        // Avoid: -value because INT32_MIN cannot be represented as a positive int32_t. Convert through uint32_t instead.
        uint32_t magnitude = 0u - (uint32_t)value;

        kprintf_unsigned(
            magnitude,
            10,
            0,
            false,
            false
        );

        return;
    }

    kprintf_unsigned(
        (uint32_t)value,
        10,
        0,
        false,
        false
    );
}

void kprintf(const char *format, ...)
{
    if (format == NULL) return;

    va_list args;
    va_start(args, format);

    while (*format)
    {
        char c = *format++;

        // Normal character
        if (c != '%')
        {
            kprintf_putchar(c);
            continue;
        }

        // Trailing '%' is treated literally.
        if (*format == '\0')
        {
            kprintf_putchar('%');
            break;
        }

        // Parse optional zero-padding.
        //
        //     %04X
        //       ^
        bool zero_pad = false;

        if (*format == '0')
        {
            zero_pad = true;
            ++format;
        }

        // Parse optional field width.
        //
        // Examples:
        //
        //     %2X
        //     %04X
        //     %08X
        uint32_t width = 0;

        while (*format >= '0' && *format <= '9')
        {
            width = width * 10u + (uint32_t)(*format - '0');
            ++format;
        }

        // Missing specifier after '%' / width.
        if (*format == '\0')
        {
            kprintf_putchar('%');
            break;
        }
        char specifier = *format++;

        // Format specifier
        switch (specifier)
        {
            case '%':
            {
                kprintf_putchar('%');
            }
            break;

            // Character
            case 'c':
            {
                int value = va_arg(args, int);

                kprintf_putchar((char)value);
            }
            break;

            // String
            case 's':
            {
                const char *value = va_arg(args, const char *);

                kprintf_string(value);
            }
            break;

            // Unsigned decimal
            case 'u':
            {
                uint32_t value = va_arg(args, uint32_t);

                kprintf_unsigned(
                    value,
                    10,
                    width,
                    zero_pad,
                    false
                );
            }
            break;

            // Signed decimal
            case 'd':
            {
                int32_t value = va_arg(args, int32_t);

                /*
                 * Width/zero-padding is intentionally not applied here yet.
                 *
                 * This keeps signed formatting simple and avoids incorrect
                 * placement such as:
                 *
                 *     000-42
                 *
                 * A future formatter can implement proper "%05d" behavior
                 * if needed.
                 */
                kprintf_signed(value);
            }
            break;

            // Lowercase hexadecimal
            //
            // %x
            // %02x
            // %04x
            // %08x
            case 'x':
            {
                uint32_t value = va_arg(args, uint32_t);

                kprintf_unsigned(
                    value,
                    16,
                    width,
                    zero_pad,
                    false
                );
            }
            break;

            // Uppercase hexadecimal
            //
            // %X
            // %02X
            // %04X
            // %08X
            case 'X':
            {
                uint32_t value = va_arg(args, uint32_t);

                kprintf_unsigned(
                    value,
                    16,
                    width,
                    zero_pad,
                    true
                );
            }
            break;

            // Unknown format
            //
            // Example:
            //
            //     %q
            //
            // becomes:
            //
            //     %q
            //
            // rather than silently disappearing.
            default:
            {
                kprintf_putchar('%');

                if (zero_pad)   kprintf_putchar('0');

                if (width != 0)
                {
                    char width_buffer[10];
                    uint32_t width_i = 0;
                    uint32_t temp = width;

                    while (temp != 0)
                    {
                        width_buffer[width_i++] = (char)('0' + (temp % 10u));
                        temp /= 10u;
                    }

                    while (width_i > 0)
                    {
                        kprintf_putchar(width_buffer[--width_i]);
                    }
                }

                kprintf_putchar(specifier);
            }
            break;
        }
    }
    va_end(args);
}
