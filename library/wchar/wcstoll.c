/*
 * $Id: wchar_wcstoll.c,v 1.3 2021-02-04 12:12:27 clib4devs Exp $
*/

#ifndef _WCHAR_HEADERS_H
#include "wchar_headers.h"
#endif /* _WCHAR_HEADERS_H */

#ifndef _WCTYPE_HEADERS_H
#include <wctype.h>
#endif /* _WCTYPE_HEADERS_H */

long long
wcstoll(const wchar_t *nptr, wchar_t **endptr, int base) {
    register const wchar_t *s = nptr;
    register unsigned long long acc;
    register int c;
    register unsigned long long cutoff;
    register int neg = 0, any, cutlim;

    ENTER();

    if (base < 0 || base == 1 || base > 36) {
        if (endptr != NULL)
            *endptr = (wchar_t *) nptr;

        __set_errno(EINVAL);
        return 0;
    }

    /*
     * Skip white space and pick up leading +/- sign if any.
     * If base is 0, allow 0x for hex and 0 for octal, else
     * assume decimal; if base is already 16, allow 0x.
     */
    do {
        c = *s++;
    } while (iswspace(c));
    if (c == L'-') {
        neg = 1;
        c = *s++;
    } else if (c == L'+')
        c = *s++;
    if ((base == 0 || base == 16) &&
        c == L'0' && (*s == L'x' || *s == L'X') && iswxdigit(s[1])) {
        c = s[1];
        s += 2;
        base = 16;
    }
    if (base == 0)
        base = c == L'0' ? 8 : 10;

    /*
     * Compute the cutoff value between legal numbers and illegal
     * numbers.  That is the largest legal value, divided by the
     * base.  An input number that is greater than this value, if
     * followed by a legal input character, is too big.  One that
     * is equal to this value may be valid or not; the limit
     * between valid and invalid numbers is then based on the last
     * digit.  For instance, if the range for longs is
     * [-2147483648..2147483647] and the input base is 10,
     * cutoff will be set to 214748364 and cutlim to either
     * 7 (neg==0) or 8 (neg==1), meaning that if we have accumulated
     * a value > 214748364, or equal but the next digit is > 7 (or 8),
     * the number is too big, and we will return a range error.
     *
     * Set any if any `digits' consumed; make it negative to indicate
     * overflow.
     */
    cutoff = neg ? -(unsigned long long) LLONG_MIN : LLONG_MAX;
    cutlim = cutoff % (unsigned long long) base;
    cutoff /= (unsigned long long) base;
    for (acc = 0, any = 0;; c = *s++) {
        if (c >= L'0' && c <= L'9')
            c -= L'0';
        else if (c >= L'A' && c <= L'Z')
            c -= L'A' - 10;
        else if (c >= L'a' && c <= L'z')
            c -= L'a' - 10;
        else
            break;
        if (c >= base)
            break;
        if (any < 0 || acc > cutoff || (acc == cutoff && c > cutlim))
            any = -1;
        else {
            any = 1;
            acc *= base;
            acc += c;
        }
    }
    if (any < 0) {
        acc = neg ? LLONG_MIN : LLONG_MAX;
        __set_errno(ERANGE);
    } else if (neg)
        acc = -acc;
    if (endptr != 0)
        *endptr = (wchar_t *) (any ? s - 1 : nptr);

    RETURN(acc);
    return (acc);
}
