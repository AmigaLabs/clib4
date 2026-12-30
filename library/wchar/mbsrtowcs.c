/*
 * $Id: wchar_mbsrtowcs.c,v 1.3 2006-01-08 12:04:27 clib4devs Exp $
*/

#ifndef _WCHAR_HEADERS_H
#include "wchar_headers.h"
#endif /* _WCHAR_HEADERS_H */

/*
 * The conversion is done by mbrtowc(), one character at a time, so that it
 * follows the current locale and shares the layout of the conversion state
 * with the other restartable functions: a character that mbrtowc() left
 * unfinished in *st is completed here (C11 7.29.6.4.1).
 */
size_t
mbsrtowcs(wchar_t *ws, const char **src, size_t wn, mbstate_t *st) {
    struct _clib4 *__clib4 = __CLIB4;
    const char *s = *src;
    size_t max = MB_CUR_MAX;
    size_t cnt = 0;
    size_t l;
    wchar_t wc;
    mbstate_t count_state;

    ENTER();

    if (st == NULL)
        st = &__clib4->wide_status->_mbsrtowcs_state;

    /* Without a destination the characters are counted, with no limit.
       Counting works on a copy of the conversion state: the call that
       converts the same string afterwards starts from the same state */
    if (ws == NULL) {
        count_state = *st;
        st = &count_state;
        wn = (size_t) -1;
    }

    while (cnt < wn) {
        /* The string ends with a null character, which also ends every
           unfinished character: no byte after it is read */
        l = mbrtowc(&wc, s, max, st);
        if (l == (size_t) -2) {
            /* All of these bytes belong to one character, which goes on */
            s += max;
            continue;
        }
        if (l == (size_t) -1) {
            /* mbrtowc() has set EILSEQ for the invalid sequence */
            if (ws != NULL)
                *src = s;
            RETURN(-1);
            return (size_t) -1;
        }

        if (ws != NULL)
            ws[cnt] = wc;

        if (l == 0) {
            /* The terminating null character is stored but not counted */
            if (ws != NULL)
                *src = NULL;
            RETURN(cnt);
            return cnt;
        }

        s += l;
        cnt++;
    }

    if (ws != NULL)
        *src = s;

    RETURN(cnt);
    return cnt;
}
