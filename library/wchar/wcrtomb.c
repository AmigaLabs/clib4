/*
 * $Id: wchar_wcrtomb.c,v 1.4 2021-02-03 18:48:27 clib4devs Exp $
*/

#ifndef _WCHAR_HEADERS_H
#include "wchar_headers.h"
#endif /* _WCHAR_HEADERS_H */

#include <stdlib.h>

size_t
wcrtomb(char *s, wchar_t wchar, mbstate_t *state) {
    char buf[8]; /* C-JIS: up to 3 bytes to go back to ASCII and the NUL */

    if (state == NULL)
        state = &__CLIB4->wide_status->_wcrtomb_state;

    /* C11 7.29.6.3.3: the same as wcrtomb(buf, L'\0', state) */
    if (s == NULL) {
        s = buf;
        wchar = L'\0';
    }

    return (size_t) _wctomb_r(s, wchar, state);
}
