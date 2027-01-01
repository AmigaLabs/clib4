/*
 * $Id: math_s_scalbn.c,v 1.4 2023-07-19 12:04:24 clib4devs Exp $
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
scalbn(double x, int n) {
    uint32_t hx, lx, sign;
    uint64_t m;
    int32_t k;

    EXTRACT_WORDS(hx, lx, x);
    sign = hx & 0x80000000;
    k = (hx >> 20) & 0x7ff;
    m = ((uint64_t) (hx & 0x000fffff) << 32) | lx;

    if (k == 0x7ff) {                   /* NaN or Inf */
        if (m != 0)
            SET_HIGH_WORD(x, hx | 0x00080000);
        return x;
    }
    if (k == 0) {                       /* 0 or subnormal x */
        if (m == 0)
            return x;
        for (k = 1; (m & 0x0010000000000000ULL) == 0; k--)
            m <<= 1;
    } else {
        m |= 0x0010000000000000ULL;
    }

    /* Beyond +-50000 every finite non-zero x overflows or underflows */
    if (n > 50000)
        n = 50000;
    if (n < -50000)
        n = -50000;
    k += n;

    if (k > 0x7fe) {                    /* overflow */
        INSERT_WORDS(x, sign | 0x7ff00000, 0);
        return x;
    }
    if (k > 0) {                        /* normal result */
        INSERT_WORDS(x, sign | ((uint32_t) k << 20) | ((uint32_t) (m >> 32) & 0x000fffff), (uint32_t) m);
        return x;
    }
    if (k < -52) {                      /* underflow */
        INSERT_WORDS(x, sign, 0);
        return x;
    }
    {                                   /* subnormal result, rounded to nearest even */
        int shift = 1 - k;
        uint64_t half = 1ULL << (shift - 1);
        uint64_t rest = m & ((half << 1) - 1);

        m >>= shift;
        if (rest > half || (rest == half && (m & 1) != 0))
            m++;
    }
    INSERT_WORDS(x, sign | (uint32_t) (m >> 32), (uint32_t) m);
    return x;
}

#else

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

#endif /* __SPE__ */
