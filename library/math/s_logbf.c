/*
 * $Id: math_s_logbf.c,v 1.4 2023-07-19 12:04:23 clib4devs Exp $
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
logbf(float x) {
    uint32_t hx, ix;
    int e;

    GET_FLOAT_WORD(hx, x);
    ix = hx & 0x7fffffff;               /* |x| */
    if (ix == 0) {                      /* -inf */
        SET_FLOAT_WORD(x, 0xff800000);
        return x;
    }
    if (ix == 0x7f800000) {             /* +inf */
        SET_FLOAT_WORD(x, 0x7f800000);
        return x;
    }
    if (ix > 0x7f800000) {              /* the NaN */
        SET_FLOAT_WORD(x, hx | 0x00400000);
        return x;
    }
    e = (int) (ix >> 23);
    if (e == 0) {                       /* subnormal x */
        for (e = 1; (ix & 0x00800000) == 0; e--)
            ix <<= 1;
    }
    return (float) (e - 127);
}

#else

static const float
        two25 = 3.355443200e+07;        /* 0x4c000000 */

float
logbf(float x) {
    int32_t ix;
    GET_FLOAT_WORD(ix, x);
    ix &= 0x7fffffff;            /* high |x| */
    if (ix == 0) return (float) -1.0 / fabsf(x);
    if (ix >= 0x7f800000) return x * x;
    if (ix < 0x00800000) {
        x *= two25;         /* convert subnormal x to normal */
        GET_FLOAT_WORD(ix, x);
        ix &= 0x7fffffff;
        return (float) ((ix >> 23) - 127 - 25);
    } else
        return (float) ((ix >> 23) - 127);
}

#endif /* __SPE__ */
