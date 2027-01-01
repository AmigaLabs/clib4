/*
 * $Id: math_s_frexpf.c,v 1.4 2023-07-19 12:04:23 clib4devs Exp $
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
float
frexpf(float x, int *eptr) {
    uint32_t hx, ix;
    int e;

    GET_FLOAT_WORD(hx, x);
    ix = hx & 0x7fffffff;
    *eptr = 0;
    if (ix >= 0x7f800000 || ix == 0)            /* 0,inf,nan */
        return x;

    e = (int) (ix >> 23);
    if (e == 0) {                               /* subnormal */
        for (e = 1; (ix & 0x00800000) == 0; e--)
            ix <<= 1;
    }
    *eptr = e - 126;
    SET_FLOAT_WORD(x, (hx & 0x80000000) | (ix & 0x007fffff) | 0x3f000000);
    return x;
}

#else

static const float two25 = 3.3554432000e+07; /* 0x4c000000 */

float
frexpf(float x, int *eptr) {
    int32_t hx, ix;
    GET_FLOAT_WORD(hx, x);
    ix = 0x7fffffff & hx;
    *eptr = 0;
    if (ix >= 0x7f800000 || (ix == 0)) return x;    /* 0,inf,nan */
    if (ix < 0x00800000) {        /* subnormal */
        x *= two25;
        GET_FLOAT_WORD(hx, x);
        ix = hx & 0x7fffffff;
        *eptr = -25;
    }
    *eptr += (ix >> 23) - 126;
    hx = (hx & 0x807fffff) | 0x3f000000;
    SET_FLOAT_WORD(x, hx);
    return x;
}

#endif /* __SPE__ */
