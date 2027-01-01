/*
 * $Id: ubsan_format.c,v 1.0 2026-12-31 12:00:00 clib4devs Exp $
 *
 * Turns the data of a check into text. No memory is allocated here and no
 * printf() is used: a report may be made from anywhere.
 */
#include <float.h>
#include <string.h>

#include "ubsan_internal.h"

void
__ubsan_flush(struct ubsan_text *text) {
    if (text->used > 0)
        __ubsan_write(text->buffer, text->used);
    text->used = 0;
}

static void
put_char(struct ubsan_text *text, char c) {
    if (text->used == sizeof(text->buffer))
        __ubsan_flush(text);
    text->buffer[text->used++] = c;
}

void
__ubsan_put(struct ubsan_text *text, const char *string) {
    while (*string != '\0')
        put_char(text, *string++);
}

void
__ubsan_put_unsigned(struct ubsan_text *text, uint64_t value) {
    char digits[21];
    char *p = &digits[20];

    *p = '\0';
    do {
        *--p = (char) ('0' + (int) (value % 10));
        value /= 10;
    } while (value != 0);

    __ubsan_put(text, p);
}

static void
put_hex(struct ubsan_text *text, uint64_t value, int digits) {
    while (digits-- > 0)
        put_char(text, "0123456789abcdef"[(value >> (4 * digits)) & 15]);
}

void
__ubsan_put_address(struct ubsan_text *text, uintptr_t address) {
    int digits = sizeof(address) == 8 ? 12 : 8;

    /* 12 digits are the usual length of an address of 64 bits, not a limit */
    while (digits < (int) (2 * sizeof(address)) && ((uint64_t) address >> (4 * digits)) != 0)
        digits++;

    __ubsan_put(text, "0x");
    put_hex(text, address, digits);
}

/*
 * The same text as printf("%Lg"). The number is taken apart exactly: first
 * into 29 bits before the point and the rest behind it, 9 decimal digits to
 * an element, then that is multiplied or divided by the power of two.
 */
#define BILLION 1000000000U
#define PRECISION 6
/* The digits before the point (2 bits give less than one) and those behind it (one for each bit) */
#define BEFORE (LDBL_MAX_EXP / 29 + 3)
#define BEHIND ((LDBL_MANT_DIG - LDBL_MIN_EXP) / 9 + 8)

void
__ubsan_put_float(struct ubsan_text *text, long double value) {
    uint32_t number[BEFORE + BEHIND];
    int first = BEFORE - 1, last = BEFORE; /* the elements in use are [first, last) */
    int power = 0, point, i, digits = 0, rest = 0, exponent = 0;
    char digit[PRECISION + 1];

    if (__builtin_signbit(value)) {
        put_char(text, '-');
        value = -value;
    }

    if (value != value) {
        __ubsan_put(text, "nan");
        return;
    }

    if (value > LDBL_MAX) {
        __ubsan_put(text, "inf");
        return;
    }

    if (value == 0) {
        put_char(text, '0');
        return;
    }

    while (value >= 1) {
        value /= 2;
        power++;
    }

    while (value < 0.5L) {
        value *= 2;
        power--;
    }

    value *= 1 << 29;
    power -= 29;
    number[first] = (uint32_t) value;
    value -= number[first];
    while (value != 0) {
        value *= BILLION;
        number[last] = (uint32_t) value;
        value -= number[last++];
    }

    while (power > 0) {
        int shift = power < 29 ? power : 29;
        uint32_t carry = 0;

        for (i = last - 1; i >= first; i--) {
            uint64_t n = ((uint64_t) number[i] << shift) + carry;

            number[i] = (uint32_t) (n % BILLION);
            carry = (uint32_t) (n / BILLION);
        }

        if (carry != 0)
            number[--first] = carry;
        power -= shift;
    }

    while (power < 0) {
        int shift = -power < 9 ? -power : 9;
        uint32_t carry = 0;

        for (i = first; i < last; i++) {
            uint32_t n = number[i];

            number[i] = (n >> shift) + carry;
            carry = (n & ((1U << shift) - 1)) * (BILLION >> shift); /* 2^9 divides a billion */
        }

        if (carry != 0)
            number[last++] = carry;
        while (number[first] == 0)
            first++;
        power += shift;
    }

    /* The first digits, and whether anything but zeros follows them */
    for (i = first; i < last; i++) {
        uint32_t unit;

        for (unit = BILLION / 10; unit != 0; unit /= 10) {
            int d = (int) (number[i] / unit % 10);

            if (digits == 0 && d == 0)
                continue;
            if (digits == 0)
                for (exponent = 9 * (BEFORE - 1 - i), point = (int) unit; point >= 10; point /= 10)
                    exponent++;
            if (digits <= PRECISION)
                digit[digits++] = (char) d;
            else
                rest |= d;
        }
    }

    while (digits <= PRECISION)
        digit[digits++] = 0;

    /* A half goes to the even side */
    if (digit[PRECISION] > 5 || (digit[PRECISION] == 5 && (rest != 0 || (digit[PRECISION - 1] & 1) != 0))) {
        for (i = PRECISION - 1; i >= 0 && ++digit[i] == 10; i--)
            digit[i] = 0;
        if (i < 0) {
            digit[0] = 1;
            exponent++;
        }
    }

    digits = PRECISION;
    while (digits > 1 && digit[digits - 1] == 0)
        digits--;

    if (exponent >= -4 && exponent < PRECISION) {
        if (exponent < 0) {
            __ubsan_put(text, "0.");
            for (i = -1; i > exponent; i--)
                put_char(text, '0');
        }
        for (i = 0; i < digits || i <= exponent; i++) {
            if (i > 0 && i == exponent + 1)
                put_char(text, '.');
            put_char(text, (char) ('0' + digit[i]));
        }
    } else {
        for (i = 0; i < digits; i++) {
            if (i == 1)
                put_char(text, '.');
            put_char(text, (char) ('0' + digit[i]));
        }
        __ubsan_put(text, exponent < 0 ? "e-" : "e+");
        if (exponent < 0)
            exponent = -exponent;
        if (exponent < 10)
            put_char(text, '0');
        __ubsan_put_unsigned(text, (uint64_t) exponent);
    }
}

/* Returns 0 if the type is not an integer of a width known here */
int
__ubsan_get_integer(const struct ubsan_type *type, ubsan_value value, struct ubsan_integer *result) {
    unsigned log = type->info >> 1, width;

    if (type->kind != UBSAN_INTEGER || log > 7)
        return 0;

    width = 1U << log;
    result->high = 0;
    if (width <= 8 * sizeof(value)) {
        result->low = value;
    } else if (!__ubsan_readable(value, width / 8)) {
        /* GCC 6 passes the lower half of an index of 64 bits itself, as if it had 32 */
        result->low = (type->info & 1) != 0 ? (uint64_t) (intptr_t) value : value;
        if (width == 128 && (type->info & 1) != 0 && (intptr_t) value < 0)
            result->high = ~(uint64_t) 0;
    } else if (width == 64) {
        memcpy(&result->low, (const void *) value, 8);
    } else {
        uint64_t half[2];
        const uint16_t one = 1;
        const int little = *(const unsigned char *) &one;

        memcpy(half, (const void *) value, 16);
        result->high = half[little];
        result->low = half[!little];
    }

    /* Only the lower bits of a value that is passed directly are its own */
    if (width < 64)
        result->low &= ((uint64_t) 1 << width) - 1;

    result->negative = 0;
    if ((type->info & 1) != 0) {
        result->negative = (int) ((width == 128 ? result->high >> 63 : result->low >> (width - 1)) & 1);
        if (result->negative) {
            if (width < 64)
                result->low |= ~(uint64_t) 0 << width;
            if (width < 128)
                result->high = ~(uint64_t) 0;
        }
    }

    return 1;
}

void
__ubsan_put_value(struct ubsan_text *text, const struct ubsan_type *type, ubsan_value value) {
    struct ubsan_integer number;

    if (__ubsan_get_integer(type, value, &number)) {
        if (number.negative && number.high == ~(uint64_t) 0 && (number.low >> 63) != 0) {
            put_char(text, '-');
            __ubsan_put_unsigned(text, -number.low);
        } else if (number.high == 0 && (number.low >> 63 == 0 || (type->info & 1) == 0)) {
            __ubsan_put_unsigned(text, number.low);
        } else {
            __ubsan_put(text, "0x");
            put_hex(text, number.high, 16);
            put_hex(text, number.low, 16);
        }
    } else if (type->kind == UBSAN_FLOAT && type->info == 32) {
        uint32_t bits = (uint32_t) value;
        float f;

        memcpy(&f, &bits, sizeof(f));
        __ubsan_put_float(text, f);
    } else if (type->kind == UBSAN_FLOAT && type->info == 64) {
        double d;

        memcpy(&d, sizeof(value) == 8 ? (const void *) &value : (const void *) value, sizeof(d));
        __ubsan_put_float(text, d);
    } else if (type->kind == UBSAN_FLOAT && type->info == 8 * sizeof(long double)) {
        long double d;

        memcpy(&d, (const void *) value, sizeof(d));
        __ubsan_put_float(text, d);
    } else {
        __ubsan_put(text, "<unknown>");
    }
}

/* FILE:LINE:COLUMN, as much of it as is known */
void
__ubsan_put_location(struct ubsan_text *text, const char *file, uint32_t line, uint32_t column) {
    __ubsan_put(text, file != NULL ? file : "<unknown>");
    if (line != 0) {
        put_char(text, ':');
        __ubsan_put_unsigned(text, line);
        if (column != 0 && column != UBSAN_REPORTED) {
            put_char(text, ':');
            __ubsan_put_unsigned(text, column);
        }
    }
}

/*
 * 32 bytes of memory from just before ADDRESS, and under them a mark at
 * ADDRESS. If LENGTH is not 0, the bytes [START, START + LENGTH) are
 * underlined. Returns the column they begin at, for a label below them, or
 * -1 if they are not to be seen.
 */
#define SHOWN 32
#define NEAR 4

int
__ubsan_put_memory(struct ubsan_text *text, uintptr_t address, uintptr_t start, size_t length) {
    uintptr_t from = address < NEAR ? 0 : address - NEAR;
    char marks[4 * SHOWN];
    int i, width = 0, end = 0, column = -1;

    if (from > UINTPTR_MAX - SHOWN)
        from = UINTPTR_MAX - SHOWN;

    if (!__ubsan_readable(from, SHOWN)) {
        __ubsan_put(text, "<memory cannot be printed>\n");
        return -1;
    }

    for (i = 0; i < SHOWN; i++) {
        uintptr_t at = from + i;
        int gap = at % 8 == 0 ? 2 : 1;
        int inside = at - start < length;

        __ubsan_put(text, gap == 2 ? "  " : " ");
        put_hex(text, *(const volatile unsigned char *) at, 2);

        memset(&marks[width], inside && at != start ? '~' : ' ', gap);
        width += gap;
        if (inside && at == start)
            column = width;
        marks[width] = at == address ? '^' : inside ? '~' : ' ';
        marks[width + 1] = inside ? '~' : ' ';
        width += 2;
        if (inside || at == address)
            end = width;
    }

    put_char(text, '\n');
    for (i = 0; i < end; i++)
        put_char(text, marks[i]);
    put_char(text, '\n');

    return column;
}
