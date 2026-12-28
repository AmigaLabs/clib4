/*
 * $Id: wchar_mbrtoc16.c,v 1.0 2022-08-04 19:11:16 clib4devs Exp $
*/

#ifndef _WCHAR_HEADERS_H
#include "wchar_headers.h"
#endif /* _WCHAR_HEADERS_H */

#include <uchar.h>

size_t
mbrtoc16(char16_t *pc16, const char *s, size_t n, mbstate_t *ps) {
    static mbstate_t internal_state;
    if (!ps) ps = &internal_state;

    if (!s) return mbrtoc16(0, "", 1, ps);

    /* Only a UTF-16 low surrogate marks pending output. */
    if (ps->__count >= 0xdc00 && ps->__count <= 0xdfff) {
        if (pc16) *pc16 = ps->__count;
        ps->__count = 0;
        return -3;
    }

    wchar_t wc;
    size_t ret = mbrtowc(&wc, s, n, ps);
    if (ret <= 4) {
        if (wc >= 0x10000) {
            ps->__count = (wc & 0x3ff) + 0xdc00;
            wc = 0xd7c0 + (wc >> 10);
        }
        if (pc16) *pc16 = wc;
    }
    return ret;
}
