/*
 * $Id: stdlib_strtoll.c,v 1.6 2006-01-08 12:04:26 clib4devs Exp $
*/

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

long long
strtoll(const char *str, char **ptr, int base) {
    const char *stop = str;
    size_t num_digits_converted = 0;
    BOOL is_negative;
    long long result = 0;
    unsigned long long cutoff;
    unsigned long long sum;
    BOOL overflow = FALSE;
    int cutlim;
    char c;

    ENTER();

    SHOWSTRING(str);
    SHOWPOINTER(ptr);
    SHOWVALUE(base);

    assert(str != NULL);

    if (str == NULL) {
        SHOWMSG("invalid str parameter");

        __set_errno(EFAULT);
        goto out;
    }

    if (base < 0 || base == 1 || base > 36) {
        SHOWMSG("invalid base parameter");

        __set_errno(EINVAL);
        goto out;
    }

    /* Skip all leading blanks. */
    while ((c = (*str)) != '\0') {
        if (NOT isspace(c))
            break;

        str++;
    }

    /* The first character may be a sign. */
    if (c == '-') {
        /* It's a negative number. */
        is_negative = TRUE;

        str++;
    } else {
        /* It's not going to be negative. */
        is_negative = FALSE;

        /* But there may be a sign we will choose to
           ignore. */
        if (c == '+')
            str++;
    }

    c = (*str);

    /* There may be a leading '0x' to indicate that what
       follows is a hexadecimal number. Without a digit
       behind it, the number is just the '0'. */
    if (base == 0 || base == 16) {
        if ((c == '0') && (str[1] == 'x' || str[1] == 'X') && isxdigit((unsigned char) str[2])) {
            base = 16;

            str += 2;

            c = (*str);
        }
    }

    /* If we still don't know what base to use and the
       next letter to follow is a zero then this is
       probably a number in octal notation. */
    if (base == 0) {
        if (c == '0')
            base = 8;
        else
            base = 10;
    }

    sum = 0;

    if (1 <= base && base <= 36) {
        /* The largest sum that can take another digit, and the
           largest digit it can take then. The smallest number
           is one further from 0 than the largest one. */
        cutoff = is_negative ? (unsigned long long) LLONG_MAX + 1 : LLONG_MAX;
        cutlim = cutoff % base;
        cutoff /= base;

        while (c != '\0') {
            if ('0' <= c && c <= '9')
                c -= '0';
            else if ('a' <= c)
                c -= 'a' - 10;
            else if ('A' <= c)
                c -= 'A' - 10;
            else
                break;

            /* Ignore invalid numbers. */
            if (c >= base)
                break;

            /* All the digits belong to the number, also those
               behind an overflow. */
            if (overflow || sum > cutoff || (sum == cutoff && c > cutlim))
                overflow = TRUE;
            else
                sum = base * sum + c;

            str++;

            c = (*str);

            num_digits_converted++;
        }
    }

    /* Did we convert anything? */
    if (num_digits_converted == 0)
        goto out;

    if (overflow) {
        __set_errno(ERANGE);

        result = is_negative ? LLONG_MIN : LLONG_MAX;
    } else if (is_negative)
        result = (long long) (0 - sum);
    else
        result = (long long) sum;

    stop = str;

out:

    /* If desired, remember where we stopped reading the
       number from the buffer. */
    if (ptr != NULL)
        (*ptr) = (char *) stop;

    RETURN(result);
    return (result);
}
