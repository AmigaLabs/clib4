/*
 * $Id: math_s_frexp.c,v 1.6 2023-07-19 12:04:23 clib4devs Exp $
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
frexp(double x, int *eptr) {
    uint32_t hx, lx, ix;
    int e;

    EXTRACT_WORDS(hx, lx, x);
    ix = hx & 0x7fffffff;
    *eptr = 0;
    if (ix >= 0x7ff00000 || (ix | lx) == 0)     /* 0,inf,nan */
        return x;

    e = (int) (ix >> 20);
    if (e == 0) {                               /* subnormal */
        uint64_t m = ((uint64_t) ix << 32) | lx;

        for (e = 1; (m & 0x0010000000000000ULL) == 0; e--)
            m <<= 1;
        ix = (uint32_t) (m >> 32);
        lx = (uint32_t) m;
    }
    *eptr = e - 1022;
    INSERT_WORDS(x, (hx & 0x80000000) | (ix & 0x000fffff) | 0x3fe00000, lx);
    return x;
}

#else

static const double two54 =  1.80143985094819840000e+16; /* 0x43500000, 0x00000000 */

double
frexp(double x, int *eptr) {
    int32_t hx, ix, lx;
    EXTRACT_WORDS(hx, lx, x);
    ix = 0x7fffffff & hx;
    *eptr = 0;
    if (ix >= 0x7ff00000 || ((ix | lx) == 0)) return x;    /* 0,inf,nan */
    if (ix < 0x00100000) {        /* subnormal */
        x *= two54;
        GET_HIGH_WORD(hx, x);
        ix = hx & 0x7fffffff;
        *eptr = -54;
    }
    *eptr += (ix >> 20) - 1022;
    hx = (hx & 0x800fffff) | 0x3fe00000;
    SET_HIGH_WORD(x, hx);
    return x;
}

#endif /* __SPE__ */
