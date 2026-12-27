/*
 * $Id: wchar_btowc.c,v 1.4 2021-02-03 19:11:16 clib4devs Exp $
*/

#ifndef _WCHAR_HEADERS_H
#include "wchar_headers.h"
#endif /* _WCHAR_HEADERS_H */

#include "wchar_wprintf_core.h"

wint_t
btowc(int c) {
    struct _clib4 *__clib4 = __CLIB4;

    mbstate_t *mbs = &__clib4->wide_status->_mbtowc_state;
    int retval = 0;
    wchar_t pwc;
    char b;

    if (c == EOF)
        return WEOF;

    b = (char) c;

    /* The NUL byte is a valid character, the null wide character, in every
     * encoding; the conversion below answers 0 for it and not 1. */
    if (b == '\0')
        return L'\0';

    /* Put mbs in initial state. */
    memset(mbs, '\0', sizeof(mbstate_t));

    retval = _mbtowc_r(&pwc, &b, 1, mbs);

    if (retval != 1) {
        return WEOF;
    } else {
        return (wint_t) pwc;
    }
}
