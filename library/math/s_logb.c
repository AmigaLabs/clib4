/*
 * $Id: math_s_logb.c,v 1.9 2023-07-19 12:04:23 clib4devs Exp $
*/

#ifndef _MATH_HEADERS_H
#include "math_headers.h"
#endif /* _MATH_HEADERS_H */

#ifdef __SPE__

/*
 * SPE arithmetic has no infinity, NaN or denormal: an operation with one of
 * them as operand or result gives a saturated number or zero. This version
 * works on the bits alone.
 */
double
logb(double x) {
    uint32_t lx, ix;
    int e;

    EXTRACT_WORDS(ix, lx, x);
    ix &= 0x7fffffff;                   /* high |x| */
    if ((ix | lx) == 0) {               /* -inf */
        INSERT_WORDS(x, 0xfff00000, 0);
        return x;
    }
    if (ix >= 0x7ff00000) {             /* +inf for an infinity, the NaN for a NaN */
        if (((ix & 0x000fffff) | lx) == 0) {
            INSERT_WORDS(x, 0x7ff00000, 0);
        } else {
            GET_HIGH_WORD(ix, x);
            SET_HIGH_WORD(x, ix | 0x00080000);
        }
        return x;
    }
    e = (int) (ix >> 20);
    if (e == 0) {                       /* subnormal x */
        uint64_t m = ((uint64_t) ix << 32) | lx;

        for (e = 1; (m & 0x0010000000000000ULL) == 0; e--)
            m <<= 1;
    }
    return (double) (e - 1023);
}

#else

static const double
        two54 = 1.80143985094819840000e+16;    /* 43500000 00000000 */

double
logb(double x) {
    int32_t lx, ix;
    EXTRACT_WORDS(ix, lx, x);
    ix &= 0x7fffffff;            /* high |x| */
    if ((ix | lx) == 0) return -1.0 / fabs(x);
    if (ix >= 0x7ff00000) return x * x;
    if (ix < 0x00100000) {
        x *= two54;         /* convert subnormal x to normal */
        GET_HIGH_WORD(ix, x);
        ix &= 0x7fffffff;
        return (double) ((ix >> 20) - 1023 - 54);
    } else
        return (double) ((ix >> 20) - 1023);
}

#endif /* __SPE__ */
