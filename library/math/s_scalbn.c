/*
 * $Id: math_s_scalbn.c,v 1.4 2023-07-19 12:04:24 clib4devs Exp $
*/

#ifndef _MATH_HEADERS_H
#include "math_headers.h"
#endif /* _MATH_HEADERS_H */

static const double
        two54 = 1.80143985094819840000e+16, /* 0x43500000, 0x00000000 */
        twom54 = 5.55111512312578270212e-17, /* 0x3C900000, 0x00000000 */
        huge = 1.0e+300,
        tiny = 1.0e-300;

double
scalbn(double x, int n) {
    int32_t k, hx, lx;
    EXTRACT_WORDS(hx, lx, x);
    k = (hx & 0x7ff00000) >> 20;        /* extract exponent */
    if (k == 0) {                /* 0 or subnormal x */
        if ((lx | (hx & 0x7fffffff)) == 0) return x; /* +-0 */
        x *= two54;
        GET_HIGH_WORD(hx, x);
        k = ((hx & 0x7ff00000) >> 20) - 54;
        if (n < -50000) return tiny * x;    /*underflow*/
    }
    if (k == 0x7ff) return x + x;        /* NaN or Inf */
    /* Beyond +-50000 every finite non-zero x overflows or underflows; bound
     * n first, so that k + n cannot overflow (signed overflow is undefined,
     * and the compiler removed the old check after the addition). */
    if (n > 50000) return huge * copysign(huge, x);    /*overflow*/
    if (n < -50000) return tiny * copysign(tiny, x);   /*underflow*/
    k = k + n;
    if (k > 0x7fe) return huge * copysign(huge, x); /* overflow  */
    if (k > 0)                /* normal result */
    {
        SET_HIGH_WORD(x, (hx & 0x800fffff) | (k << 20));
        return x;
    }
    if (k <= -54)
        return tiny * copysign(tiny, x);    /*underflow*/
    k += 54;                /* subnormal result */
    SET_HIGH_WORD(x, (hx & 0x800fffff) | (k << 20));
    return x * twom54;
}
