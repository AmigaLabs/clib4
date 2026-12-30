/*
 * $Id: wchar_mbsnrtowcs.c,v 1.3 2006-01-08 12:04:27 clib4devs Exp $
*/

#ifndef _WCHAR_HEADERS_H
#include "wchar_headers.h"
#endif /* _WCHAR_HEADERS_H */

/*
 * As mbsrtowcs(), with at most n bytes of the string read. A character
 * that these n bytes do not complete is left unconverted: *src then points
 * to its first byte and the conversion state is the initial one.
 */
size_t
mbsnrtowcs(wchar_t *wcs, const char **src, size_t n, size_t wn, mbstate_t *st) {
    struct _clib4 *__clib4 = __CLIB4;
    const char *s = *src;
    size_t cnt = 0;
    size_t l;
    wchar_t wc;
    mbstate_t count_state;

    if (st == NULL)
        st = &__clib4->wide_status->_mbsrtowcs_state;

    /* Counting leaves the caller's conversion state as it is, see mbsrtowcs() */
    if (wcs == NULL) {
        count_state = *st;
        st = &count_state;
        wn = (size_t) -1;
    }

    while (cnt < wn && n > 0) {
        l = mbrtowc(&wc, s, n, st);
        if (l == (size_t) -1) {
            if (wcs != NULL)
                *src = s;
            return (size_t) -1;
        }
        if (l == (size_t) -2) {
            st->__count = 0;
            break;
        }

        if (wcs != NULL)
            wcs[cnt] = wc;

        if (l == 0) {
            if (wcs != NULL)
                *src = NULL;
            return cnt;
        }

        s += l;
        n -= l;
        cnt++;
    }

    if (wcs != NULL)
        *src = s;

    return cnt;
}
