/*
 * $Id: math_s_scalbnf.c,v 1.3 2023-07-19 12:04:24 clib4devs Exp $
 */

#ifndef _MATH_HEADERS_H
#include "math_headers.h"
#endif /* _MATH_HEADERS_H */

static const float
        two25 = 3.355443200e+07,    /* 0x4c000000 */
        twom25 = 2.9802322388e-08,    /* 0x33000000 */
        huge = 1.0e+30,
        tiny = 1.0e-30;

float
scalbnf(float x, int n) {
    int32_t k, ix;
    GET_FLOAT_WORD(ix, x);
    k = (ix & 0x7f800000) >> 23;        /* extract exponent */
    if (k == 0) {                /* 0 or subnormal x */
        if ((ix & 0x7fffffff) == 0) return x; /* +-0 */
        x *= two25;
        GET_FLOAT_WORD(ix, x);
        k = ((ix & 0x7f800000) >> 23) - 25;
        if (n < -50000) return tiny * x;    /*underflow*/
    }
    if (k == 0xff) return x + x;        /* NaN or Inf */
    /* Beyond +-50000 every finite non-zero x overflows or underflows; bound
     * n first, so that k + n cannot overflow (signed overflow is undefined,
     * and the compiler removed the old check after the addition). */
    if (n > 50000) return huge * copysignf(huge, x);    /*overflow*/
    if (n < -50000) return tiny * copysignf(tiny, x);   /*underflow*/
    k = k + n;
    if (k > 0xfe) return huge * copysignf(huge, x); /* overflow  */
    if (k > 0)                /* normal result */
    {
        SET_FLOAT_WORD(x, (ix & 0x807fffff) | (k << 23));
        return x;
    }
    if (k <= -25)
        return tiny * copysignf(tiny, x);    /*underflow*/
    k += 25;                /* subnormal result */
    SET_FLOAT_WORD(x, (ix & 0x807fffff) | (k << 23));
    return x * twom25;
}
