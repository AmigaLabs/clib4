/*
 * $Id: wchar_btowc.c,v 1.4 2021-02-03 19:11:16 clib4devs Exp $
*/

#ifndef _WCHAR_HEADERS_H
#include "wchar_headers.h"
#endif /* _WCHAR_HEADERS_H */

#include "wchar_wprintf_core.h"

wint_t
btowc(int c) {
    mbstate_t mbs;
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

    /* A state of its own, in the initial state: the state that mbtowc()
     * keeps between its calls is not this function's to reset. */
    memset(&mbs, '\0', sizeof(mbstate_t));

    retval = _mbtowc_r(&pwc, &b, 1, &mbs);

    if (retval != 1) {
        return WEOF;
    } else {
        return (wint_t) pwc;
    }
}
