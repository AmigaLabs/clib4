/*
 * $Id: stdio_vfprintf.c,v 1.28 2024-07-12 17:42:43 clib4devs Exp $
*/

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

#ifndef _WCHAR_HEADERS_H
#include "wchar_headers.h"
#endif /* _WCHAR_HEADERS_H */

#ifndef _MATH_HEADERS_H
#include "math_headers.h"
#endif /* _MATH_HEADERS_H */

#ifndef _CTYPE_HEADERS_H
#include "ctype_headers.h"
#endif /* _CTYPE_HEADERS_H */

#include <sys/param.h> // max
#include "wchar_wprintf_core.h"

#ifdef __SPE__
#include "shared_library/classic_abi.h"
#endif

static void pad(struct _clib4 *__clib4, Out *f, char c, int w, int l, int fl);

static void out_init_file(Out *out, FILE *f) {
    out->buffer = NULL;
    out->buffer_size = f->size;
    out->buffer_pos = f->position;
    out->file = f;
    out->failed = 0;
}

static void out(struct _clib4 *__clib4, Out *_out, const char *text, size_t l) {
    size_t length = l > 0 ? l : 0U;
    if (!length) {
        return;
    }

    if (_out->file != NULL) {
        const char *w = text;
        _out->buffer_pos += length;
        while (length--) {
            if (__fputc(__clib4, *w++, _out->file, (((struct iob *) _out->file)->iob_Flags & IOBF_BUFFER_MODE)) == EOF)
                _out->failed = 1;
        }
    } else {
        // Write into a bounded buffer.
        size_t avail = _out->buffer_size - _out->buffer_pos;
        if (length > avail) {
            length = avail;
        }
        memcpy(_out->buffer + _out->buffer_pos, text, (length * sizeof(char)));
        _out->buffer_pos += length;
    }
}

static void pad(struct _clib4 *__clib4, Out *f, char c, int w, int l, int fl) {
    char _pad[256];
    const int _psz = (int) (sizeof(_pad));

    if ((fl & (LEFT_ADJ | ZERO_PAD)) || (l >= w))
        return;
    l = (w - l);
    memset(_pad, c, (size_t)((l > _psz) ? _psz : l));
    for (; (l >= _psz); l -= _psz) {
        out(__clib4, f, _pad, _psz);
    }
    out(__clib4, f, _pad, l);
}


static const char xdigits[16] = {
    '0', '1', '2', '3', '4', '5', '6', '7',
    '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'
};

static const char bdigits[2] = {
    '0', '1'
};

static char *fmt_x(uintmax_t x, char *s, int lower) {
    for (; x; x >>= 4) {
        *--s = (char) (xdigits[(x & 15)] | lower);
    }
    return s;
}

static char *fmt_b(uintmax_t x, char *s, int lower) {
    for (; x; x >>= 1) {
        *--s = (char) (bdigits[(x & 1)] | lower);
    }
    return s;
}

static char *fmt_o(uintmax_t x, char *s) {
    for (; x; x >>= 3) {
        *--s = (char) ('0' + (x & 7));
    }
    return s;
}

static char *fmt_u(uintmax_t x, char *s) {
    uintmax_t y;
    for (; x > ULONG_MAX; x /= 10) {
        *--s = (char) ('0' + x % 10);
    }
    for (y = x; y; y /= 10) {
        *--s = (char) ('0' + y % 10);
    }
    return s;
}

typedef void (*pop_arg_long_double_t)(union arg *arg, va_list *ap);
static void pop_arg_long_double(union arg *arg, va_list *ap) {
#ifdef __SPE__
    if (CLASSIC_VA_LIST(*ap)) {
        arg->f = classic_va_arg_double(*ap);
        return;
    }
#endif
    arg->f = va_arg(*ap, long double);
}

static inline void pop_arg(union arg *arg, int type, va_list *ap, pop_arg_long_double_t pop_arg_long_double) {
    /* Give the compiler a hint for optimizing the switch. */
    if ((unsigned) type > _MAXSTATE) {
        return;
    }
    switch (type) {
        case _PTR:
            arg->p = va_arg(*ap, void * );
            break;
        case _INT:
            arg->i = va_arg(*ap, int);
            break;
        case _UINT:
            arg->i = va_arg(*ap, unsigned int);
            break;
        case _LONG:
            arg->i = va_arg(*ap, long);
            break;
        case _ULONG:
            arg->i = va_arg(*ap, unsigned long);
            break;
        case _ULLONG:
            arg->i = va_arg(*ap, unsigned long long);
            break;
        case _SHORT:
            arg->i = (short) va_arg(*ap, int);
            break;
        case _USHORT:
            arg->i = (unsigned short) va_arg(*ap, int);
            break;
        case _CHAR:
            arg->i = (signed char) va_arg(*ap, int);
            break;
        case _UCHAR:
            arg->i = (unsigned char) va_arg(*ap, int);
            break;
        case _LLONG:
            arg->i = va_arg(*ap, long long);
            break;
        case _SIZET:
            arg->i = va_arg(*ap, size_t);
            break;
        case _IMAX:
            arg->i = va_arg(*ap, intmax_t);
            break;
        case _UMAX:
            arg->i = va_arg(*ap, uintmax_t);
            break;
        case _PDIFF:
            arg->i = va_arg(*ap, ptrdiff_t);
            break;
        case _UIPTR:
            arg->i = (uintptr_t) va_arg(*ap, void * );
            break;
        case _DBL:
#ifdef __SPE__
            if (CLASSIC_VA_LIST(*ap)) {
                arg->f = classic_va_arg_double(*ap);
                break;
            }
#endif
            arg->f = va_arg(*ap, double);
            break;
        case _LDBL:
            pop_arg_long_double(arg, ap);
            break;
        default:
            break;
    }
}


#if LDBL_MANT_DIG == 53
typedef char compiler_defines_long_double_incorrectly[9 - (int) sizeof(long double)];
#endif

typedef int (*fmt_fp_t)(struct _clib4 *__clib4, Out *f, long_double y, int w, int p, int fl, int t);

static int fmt_fp(struct _clib4 *__clib4, Out *f, long double y, int w, int p, int fl, int t) {
    uint32_t big[(LDBL_MANT_DIG + 28) / 29 + 1          // mantissa expansion
                 + (LDBL_MAX_EXP + LDBL_MANT_DIG + 28 + 8) / 9]; // exponent expansion
    uint32_t *a, *d, *r, *z;
    int e2 = 0, e, i, j, l;
    char buf[9 + LDBL_MANT_DIG / 4], *s;
    const char *prefix = "-0X+0X 0X-0x+0x 0x";
    int pl;
    char ebuf0[3 * sizeof(int)], *ebuf = &ebuf0[3 * sizeof(int)], *estr = 0;

    pl = 1;
    if (signbit(y)) {
        y = -y;
    } else if (fl & MARK_POS) {
        prefix += 3;
    } else if (fl & PAD_POS) {
        prefix += 6;
    } else prefix++, pl = 0;

    if (!isfinite(y)) {
        char *s = (t & 32) ? "inf" : "INF";
#ifdef __SPE__
        /* An SPE compare takes a NaN for a number, so y != y is never
           true: isnan() looks at the bits */
        if (isnan(y)) s = (t & 32) ? "nan" : "NAN";
#else
        if (y != y) s = (t & 32) ? "nan" : "NAN";
#endif
        pad(__clib4, f, ' ', w, 3 + pl, fl & ~ZERO_PAD);
        out(__clib4, f, prefix, pl);
        out(__clib4, f, s, 3);
        pad(__clib4, f, ' ', w, 3 + pl, fl ^ LEFT_ADJ);
        return MAX(w, 3 + pl);
    }

    y = frexpl(y, &e2) * 2;
    if (y) e2--;

    if ((t | 32) == 'a') {
        long_double round = 8.0;
        int re;

        if (t & 32) prefix += 9;
        pl += 2;

        if (p < 0 || p >= LDBL_MANT_DIG / 4 - 1) re = 0;
        else re = LDBL_MANT_DIG / 4 - 1 - p;

        if (re) {
            round *= 1 << (LDBL_MANT_DIG % 4);
            while (re--) round *= 16;
            if (*prefix == '-') {
                y = -y;
                y -= round;
                y += round;
                y = -y;
            } else {
                y += round;
                y -= round;
            }
        }

        estr = fmt_u(e2 < 0 ? -e2 : e2, ebuf);
        if (estr == ebuf) *--estr = '0';
        *--estr = (e2 < 0 ? '-' : '+');
        *--estr = t + ('p' - 'a');

        s = buf;
        do {
            int x = y;
            *s++ = xdigits[x] | (t & 32);
            y = 16 * (y - x);
            if (s - buf == 1 && (y || p > 0 || (fl & ALT_FORM))) *s++ = '.';
        } while (y);

        if (p > INT_MAX - 2 - (ebuf - estr) - pl)
            return -1;
        if (p && s - buf - 2 < p)
            l = (p + 2) + (ebuf - estr);
        else
            l = (s - buf) + (ebuf - estr);

        pad(__clib4, f, ' ', w, pl + l, fl);
        out(__clib4, f, prefix, pl);
        pad(__clib4, f, '0', w, pl + l, fl ^ ZERO_PAD);
        out(__clib4, f, buf, s - buf);
        pad(__clib4, f, '0', l - (ebuf - estr) - (s - buf), 0, 0);
        out(__clib4, f, estr, ebuf - estr);
        pad(__clib4, f, ' ', w, pl + l, fl ^ LEFT_ADJ);
        return MAX(w, pl + l);
    }
    if (p < 0)
        p = 6;

    if (y)
        y *= 0x1p28, e2 -= 28;

    if (e2 < 0)
        a = r = z = big;
    else
        a = r = z = big + sizeof(big) / sizeof(*big) - LDBL_MANT_DIG - 1;

    do {
        *z = y;
        y = 1000000000 * (y - *z++);
    } while (y);

    while (e2 > 0) {
        uint32_t carry = 0;
        int sh = MIN(29, e2);
        for (d = z - 1; d >= a; d--) {
            uint64_t x = ((uint64_t) * d << sh) + carry;
            *d = x % 1000000000;
            carry = x / 1000000000;
        }
        if (carry) *--a = carry;
        while (z > a && !z[-1]) z--;
        e2 -= sh;
    }
    while (e2 < 0) {
        uint32_t carry = 0, *b;
        int sh = MIN(9, -e2), need = 1 + (p + LDBL_MANT_DIG / 3U + 8) / 9;
        for (d = a; d < z; d++) {
            uint32_t rm = *d & (1 << sh) - 1;
            *d = (*d >> sh) + carry;
            carry = (1000000000 >> sh) * rm;
        }
        if (!*a) a++;
        if (carry) *z++ = carry;
        /* Avoid (slow!) computation past requested precision */
        b = (t | 32) == 'f' ? r : a;
        if (z - b > need) z = b + need;
        e2 += sh;
    }

    if (a < z)
        for (i = 10, e = 9 * (r - a); *a >= (uint32) i; i *= 10, e++);
    else
        e = 0;

    /* Perform rounding: j is precision after the radix (possibly neg) */
    j = p - ((t | 32) != 'f') * e - ((t | 32) == 'g' && p);
    if (j < 9 * (z - r - 1)) {
        uint32_t x;
        /* We avoid C's broken division of negative numbers */
        d = r + 1 + ((j + 9 * LDBL_MAX_EXP) / 9 - LDBL_MAX_EXP);
        j += 9 * LDBL_MAX_EXP;
        j %= 9;
        for (i = 10, j++; j < 9; i *= 10, j++);
        x = *d % i;
        /* Are there any significant digits past j? */
        if (x || d + 1 != z) {
            long_double round = 2 / LDBL_EPSILON;
            long_double small;
            if ((*d / i & 1) || (i == 1000000000 && d > a && (d[-1] & 1)))
                round += 2;
            if (x < (uint32) i / 2)
                small = 0x0.8p0;
            else if (x == (uint32) i / 2 && d + 1 == z)
                small = 0x1.0p0;
            else
                small = 0x1.8p0;
            if (pl && *prefix == '-') round *= -1, small *= -1;
            *d -= x;
            /* Decide whether to round by probing round+small */
            if (round + small != round) {
                *d = *d + i;
                while (*d > 999999999) {
                    *d-- = 0;
                    if (d < a) *--a = 0;
                    (*d)++;
                }
                for (i = 10, e = 9 * (r - a); *a >= (uint32) i; i *= 10, e++);
            }
        }
        if (z > d + 1)
            z = d + 1;
    }
    for (; z > a && !z[-1]; z--);

    if ((t | 32) == 'g') {
        if (!p) p++;
        if (p > e && e >= -4) {
            t--;
            p -= e + 1;
        } else {
            t -= 2;
            p--;
        }
        if (!(fl & ALT_FORM)) {
            /* Count trailing zeros in last place */
            if (z > a && z[-1]) for (i = 10, j = 0; z[-1] % i == 0; i *= 10, j++);
            else j = 9;
            if ((t | 32) == 'f')
                p = MIN(p, MAX(0, 9 * (z - r - 1) - j));
            else
                p = MIN(p, MAX(0, 9 * (z - r - 1) + e - j));
        }
    }
    if (p > INT_MAX - 1 - (p || (fl & ALT_FORM)))
        return -1;
    l = 1 + p + (p || (fl & ALT_FORM));
    if ((t | 32) == 'f') {
        if (e > INT_MAX - l) return -1;
        if (e > 0) l += e;
    } else {
        estr = fmt_u(e < 0 ? -e : e, ebuf);
        while (ebuf - estr < 2) *--estr = '0';
        *--estr = (e < 0 ? '-' : '+');
        *--estr = t;
        if (ebuf - estr > INT_MAX - l) return -1;
        l += ebuf - estr;
    }

    if (l > INT_MAX - pl)
        return -1;
    pad(__clib4, f, ' ', w, pl + l, fl);
    out(__clib4, f, prefix, pl);
    pad(__clib4, f, '0', w, pl + l, fl ^ ZERO_PAD);

    if ((t | 32) == 'f') {
        if (a > r) a = r;
        for (d = a; d <= r; d++) {
            char *s = fmt_u(*d, buf + 9);
            if (d != a)
                while (s > buf)
                    *--s = '0';
            else if (s == buf + 9)
                *--s = '0';
            out(__clib4, f, s, buf + 9 - s);
        }
        if (p || (fl & ALT_FORM))
            out(__clib4, f, ".", 1);
        for (; d < z && p > 0; d++, p -= 9) {
            char *s = fmt_u(*d, buf + 9);
            while (s > buf)
                *--s = '0';
            out(__clib4, f, s, MIN(9, p));
        }
        pad(__clib4, f, '0', p + 9, 9, 0);
    } else {
        if (z <= a)
            z = a + 1;
        for (d = a; d < z && p >= 0; d++) {
            char *s = fmt_u(*d, buf + 9);
            if (s == buf + 9)
                *--s = '0';
            if (d != a)
                while (s > buf)
                    *--s = '0';
            else {
                out(__clib4, f, s++, 1);
                if (p > 0 || (fl & ALT_FORM))
                    out(__clib4, f, ".", 1);
            }
            out(__clib4, f, s, MIN(buf + 9 - s, p));
            p -= buf + 9 - s;
        }
        pad(__clib4, f, '0', p + 18, 18, 0);
        out(__clib4, f, estr, ebuf - estr);
    }

    pad(__clib4, f, ' ', w, pl + l, fl ^ LEFT_ADJ);

    return MAX(w, pl + l);
}

static int getint(char **s) {
    int i;
    for (i = 0; isdigit(**s); (*s)++) {
        if ((uint32) i > INT_MAX / 10U || **s - '0' > INT_MAX - 10 * i) i = -1;
        else i = 10 * i + (**s - '0');
    }
    return i;
}

static int printf_core(struct _clib4 *__clib4, Out *f, const char *fmt, va_list *ap, union arg *nl_arg, int *nl_type, fmt_fp_t fmt_fp,
                       pop_arg_long_double_t pop_arg_long_double) {
    char *a, *z, *s = (char *) fmt;
    unsigned l10n = 0, fl;
    int w, p, xp;
    union arg arg;
    int argpos;
    unsigned st, ps;
    int cnt = 0, l = 0;
    size_t i;
    char buf[sizeof(uintmax_t) * 3 + 3 + LDBL_MANT_DIG / 4];
    const char *prefix;
    int t, pl;
    wchar_t wc[2], *ws;
    /* wctomb() writes up to 6 bytes in a UTF-8 locale; MB_LEN_MAX is 1. */
    char mb[8];

    for (;;) {
        /* This error is only specified for snprintf, but since it's
         * unspecified for other forms, do the same. Stop immediately
         * on overflow; otherwise %n could produce wrong results. */
        if (l > INT_MAX - cnt)
            goto overflow;

        /* Update output count, end loop when fmt is exhausted */
        cnt += l;
        if (!*s)
            break;

        /* Handle literal text and %% format specifiers */
        for (a = s; *s && *s != '%'; s++);
        for (z = s; s[0] == '%' && s[1] == '%'; z++, s += 2);
        if (z - a > INT_MAX - cnt)
            goto overflow;
        l = z - a;
        if (f)
            out(__clib4, f, a, l);
        if (l)
            continue;

        if (isdigit(s[1]) && s[2] == '$') {
            l10n = 1;
            argpos = s[1] - '0';
            s += 3;
        } else {
            argpos = -1;
            s++;
        }

        /* Read modifier flags */
        for (fl = 0; (unsigned) *s - ' ' < 32 && (FLAGMASK & (1U << *s - ' ')); s++)
            fl |= 1U << *s - ' ';

        /* Read field width */
        if (*s == '*') {
            if (isdigit(s[1]) && s[2] == '$') {
                l10n = 1;
                if (!f)
                    nl_type[s[1] - '0'] = _INT, w = 0;
                else
                    w = nl_arg[s[1] - '0'].i;
                s += 3;
            }
            else if (!l10n) {
                w = f ? va_arg(*ap, int) : 0;
                s++;
            }
            else
                goto inval;
            if (w < 0)
                fl |= LEFT_ADJ, w = -w;
        }
        else if ((w = getint(&s)) < 0)
            goto overflow;

        /* Read precision */
        if (*s == '.' && s[1] == '*') {
            if (isdigit(s[2]) && s[3] == '$') {
                if (!f)
                    nl_type[s[2] - '0'] = _INT, p = 0;
                else
                    p = nl_arg[s[2] - '0'].i;
                s += 4;
            }
            else if (!l10n) {
                p = f ? va_arg(*ap, int) : 0;
                s += 2;
            }
            else
                goto inval;
            xp = (p >= 0);
        }
        else if (*s == '.') {
            s++;
            p = getint(&s);
            xp = 1;
        }
        else {
            p = -1;
            xp = 0;
        }

        /* Format specifier state machine */
        st = 0;
        do {
            if (OOB(*s))
                goto inval;
            ps = st;
            st = states[st]
            S(*s++);
        } while (st - 1 < _STOP);
        if (!st)
            goto inval;

        /* Check validity of argument type (nl/normal) */
        if (st == _NOARG) {
            if (argpos >= 0)
                goto inval;
        } else {
            if (argpos >= 0) {
                if (!f)
                    nl_type[argpos] = st;
                else
                    arg = nl_arg[argpos];
            }
            else if (f) {
                pop_arg(&arg, st, ap, pop_arg_long_double);
            }
            else
                return 0;
        }

        if (!f)
            continue;

        z = buf + sizeof(buf);
        prefix = "-+   0X0x";
        pl = 0;
        t = s[-1];

        /* Transform ls,lc -> S,C */
        if (ps && (t & 15) == 3)
            t &= ~32;

        /* - and 0 flags are mutually exclusive */
        if (fl & LEFT_ADJ)
            fl &= ~ZERO_PAD;

        switch (t) {
            case 'b':
                a = fmt_b(arg.i, z, t & 32);
                /* The prefix of 'x' and 'X' is found in the table by the
                   character; 'b' has no entry there. */
                if (arg.i && (fl & ALT_FORM))
                    prefix = (t & 32) ? "0b" : "0B", pl = 2;
                if (xp && p < 0)
                    goto overflow;
                if (xp)
                    fl &= ~ZERO_PAD;
                if (!arg.i && !p) {
                    a = z;
                    break;
                }
                p = MAX(p, z - a + !arg.i);
                break;
            case 'n':
                switch (ps) {
                    case _BARE:
                        *(int *) arg.p = cnt;
                        break;
                    case _LPRE:
                        *(long *) arg.p = cnt;
                        break;
                    case _LLPRE:
                        *(long long *) arg.p = cnt;
                        break;
                    case _HPRE:
                        *(unsigned short *) arg.p = cnt;
                        break;
                    case _HHPRE:
                        *(unsigned char *) arg.p = cnt;
                        break;
                    case _ZTPRE:
                        *(size_t *) arg.p = cnt;
                        break;
                    case _JPRE:
                        *(uintmax_t *) arg.p = cnt;
                        break;
                }
                continue;
            case 'p':
                p = MAX((uint32) p, 2 * sizeof(void *));
                t = 'x';
                fl |= ALT_FORM;
                /* fallthrough */
            case 'x':
            case 'X':
                a = fmt_x(arg.i, z, t & 32);
                if (arg.i && (fl & ALT_FORM))
                    prefix += (t >> 4), pl = 2;
                if (0) {
                    case 'o':
                        a = fmt_o(arg.i, z);
                    if ((fl & ALT_FORM) && p < z - a + 1) p = z - a + 1;
                }
                if (0) {
                    case 'd':
                    case 'i':
                        pl = 1;
                    if (arg.i > INTMAX_MAX) {
                        arg.i = -arg.i;
                    } else if (fl & MARK_POS) {
                        prefix++;
                    } else if (fl & PAD_POS) {
                        prefix += 2;
                    } else pl = 0;
                    case 'u':
                        a = fmt_u(arg.i, z);
                }
                if (xp && p < 0)
                    goto overflow;
                if (xp)
                    fl &= ~ZERO_PAD;
                if (!arg.i && !p) {
                    a = z;
                    break;
                }
                p = MAX(p, z - a + !arg.i);
                break;
            case 'c':
                *(a = z - (p = 1)) = arg.i;
                fl &= ~ZERO_PAD;
                break;
            case 'm':
                if (1)
                    a = strerror(errno);
                else
            /* fallthrough */
            case 's':
                a = arg.p ? arg.p : "(null)";
                z = a + strnlen(a, p < 0 ? INT_MAX : p);
                if (p < 0 && *z)
                    goto overflow;
                p = z - a;
                fl &= ~ZERO_PAD;
                break;
            case 'C':
                wc[0] = arg.i;
                wc[1] = 0;
                arg.p = wc;
                p = -1;
                /* fallthrough */
            case 'S':
                /* NULL prints "(null)", as for %s. */
                if (arg.p == NULL)
                    arg.p = (void *) L"(null)";
                ws = arg.p;
                for (i = l = 0; i < 0U + p && *ws && (l = wctomb(mb, *ws++)) >= 0 && (uint32) l <= p - i; i += l);
                if (l < 0)
                    return -1;
                if (i > INT_MAX)
                    goto overflow;
                p = i;
                pad(__clib4, f, ' ', w, p, fl);
                ws = arg.p;
                for (i = 0; i < 0U + p && *ws && i + (l = wctomb(mb, *ws++)) <= (uint32) p; i += l)
                    out(__clib4, f, mb, l);
                pad(__clib4, f, ' ', w, p, fl ^ LEFT_ADJ);
                l = w > p ? w : p;
                continue;
            case 'e':
            case 'f':
            case 'g':
            case 'a':
            case 'E':
            case 'F':
            case 'G':
            case 'A':
                if (xp && p < 0)
                    goto overflow;
                l = fmt_fp(__clib4, f, arg.f, w, p, fl, t);
                if (l < 0)
                    goto overflow;
                continue;
        }

        if (p < z - a)
            p = z - a;
        if (p > INT_MAX - pl)
            goto overflow;
        if (w < pl + p)
            w = pl + p;
        if (w > INT_MAX - cnt)
            goto overflow;

        pad(__clib4, f, ' ', w, pl + p, fl);
        out(__clib4, f, prefix, pl);
        pad(__clib4, f, '0', w, pl + p, fl ^ ZERO_PAD);
        pad(__clib4, f, '0', p, z - a, 0);
        out(__clib4, f, a, z - a);
        pad(__clib4, f, ' ', w, pl + p, fl ^ LEFT_ADJ);

        l = w;
    }

    if (f)
        return cnt;
    if (!l10n)
        return 0;

    for (i = 1; i <= NL_ARGMAX && nl_type[i]; i++)
        pop_arg(nl_arg + i, nl_type[i], ap, pop_arg_long_double);
    for (; i <= NL_ARGMAX && !nl_type[i]; i++);
    if (i <= NL_ARGMAX)
        goto inval;
    return 1;

inval:
    __set_errno(EINVAL);
    return -1;
overflow:
    __set_errno(EOVERFLOW);
    return -1;
}

int
vfprintf(FILE *f, const char *format, va_list ap) {
    struct _clib4 *__clib4 = __CLIB4;

    __flockfile_r(__clib4, f);
    int result = __vfprintf_r(__clib4, f, format, ap);
    __funlockfile_r(__clib4, f);

    return result;
}

int
__vfprintf_r(struct _clib4 *__clib4, FILE *f, const char *format, va_list ap) {
    va_list ap2;
    int ret, nl_type[NL_ARGMAX + 1] = {0};
    union arg nl_arg[NL_ARGMAX + 1] = {0};

    ENTER();
    SHOWPOINTER(f);
    SHOWSTRING(format);

	if (f == NULL) {
		__set_errno(EBADF);
		RETURN(EOF);
		return EOF;
	}

    /* out() stores into the stream's buffer directly: set the stream up for
       writing first, as fputc() does (a read-only stream fails, read data
       still buffered is given up) */
    if (__fputc_check(__clib4, f) < 0) {
        RETURN(EOF);
        return EOF;
    }

    SHOWMSG("Formatting File pointer");
    Out _out[1];
    out_init_file(_out, f);
    va_copy(ap2, ap);

    /* Collect the positional arguments ("%1$d"), if the format uses them */
    if (printf_core(__clib4, NULL, format, &ap2, nl_arg, nl_type, fmt_fp, pop_arg_long_double) < 0) {
        va_end(ap2);

        RETURN(EOF);
        return EOF;
    }

    SHOWMSG("Write result to the file");
    ret = printf_core(__clib4, _out, format, &ap2, nl_arg, nl_type, fmt_fp, pop_arg_long_double);
    if (ret != EOF) {
        struct iob *iob = (struct iob *) f;
        if (FLAG_IS_CLEAR(iob->iob_Flags, IOBF_NO_NUL)) {
            __putc(__clib4, '\0', f, (iob->iob_Flags & IOBF_BUFFER_MODE));
        }
    }
    else {
        va_end(ap2);

        __check_abort_f(__clib4);

        RETURN(EOF);
        return EOF;
    }
    va_end(ap2);

    SHOWMSG("Flush the file");
    /* Flush directly without re-locking — the caller (printf/vfprintf)
     * already holds iob_Lock via flockfile.  Using __fflush_r here would
     * nest flockfile/funlockfile, and funlockfile unconditionally clears
     * the IOBF_LOCKED flag, causing the outer funlockfile to skip
     * ReleaseSemaphore — permanently leaking the lock. */
    if (__sflush(__clib4, (struct iob *)f) != 0)
        _out->failed = 1;

    /* The count is the result only if every character was written: an
       output error is reported with a negative value (C11 7.21.6.1). */
    if (_out->failed)
        ret = EOF;

    RETURN(ret);
    return ret;
}
