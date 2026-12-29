/*
 * $Id: wchar_wcsftime.c,v 1.3 2006-01-08 12:04:27 clib4devs Exp $
*/

#ifndef _WCHAR_HEADERS_H
#include "wchar_headers.h"
#endif /* _WCHAR_HEADERS_H */

#include <time.h>

/* strftime() converts one conversion specification at a time. The text around
   them is copied as it is: it may hold characters that the locale does not
   have. */
size_t
wcsftime(wchar_t *w, size_t sz, const wchar_t *fmt, const struct tm *v) {
    size_t pos = 0;

    ENTER();

    if ((!w) || (!fmt) || (!sz) || (!v)) {
        __set_errno(EINVAL);
        RETURN(0U);
        return 0U;
    }

    while (*fmt != L'\0') {
        char spec[5] = "x%"; /* the 'x' tells an empty result from an error */
        char text[256];
        wchar_t wide[256];
        size_t len = 2, num;

        if (*fmt != L'%') {
            if (pos + 1 >= sz)
                goto failed;
            w[pos++] = *fmt++;
            continue;
        }

        fmt++;
        if (*fmt == L'E' || *fmt == L'O')
            spec[len++] = (char) *fmt++;

        if (*fmt == L'\0')
            break;

        if (*fmt > 0 && *fmt <= 0x7f) {
            spec[len] = (char) *fmt++;

            if (strftime(text, sizeof(text), spec, v) == 0)
                goto failed;

            num = mbstowcs(wide, text + 1, sizeof(wide) / sizeof(wide[0]));
            if (num == (size_t) -1)
                goto failed;
        } else {
            /* Not a conversion: copied as written, as strftime() does */
            for (num = 0; num < len - 1; num++)
                wide[num] = (wchar_t) spec[num + 1];
            wide[num++] = *fmt++;
        }

        if (num >= sz - pos)
            goto failed;

        memcpy(w + pos, wide, num * sizeof(wchar_t));
        pos += num;
    }

    w[pos] = L'\0';

    RETURN(pos);
    return pos;

failed:
    w[0] = L'\0';

    RETURN(0U);
    return 0U;
}
