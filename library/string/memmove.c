/*
 * $Id: string_memmove.c,v 1.9 2003-09-22 09:02:51 clib4devs Exp $
*/

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#ifndef _STRING_HEADERS_H
#include "string_headers.h"
#endif /* _STRING_HEADERS_H */

void *
memmove(void *dest, const void *src, size_t len) {
    void *result = dest;

    assert((len == 0) || (dest != NULL && src != NULL && (int) len > 0));

    /* A length of 0, or a move onto itself, has nothing to do. It is a
       successful call: errno must not change (C11 7.5p3). */
    if (len == 0 || dest == src)
        goto out;

    if (dest == NULL || src == NULL) {
        __set_errno(EFAULT);
        goto out;
    }

    {
        DECLARE_UTILITYBASE();
        /* memmove will use Exec MoveMem that is ALWAYS optimized for any platform */
        MoveMem((APTR) src, dest, len);
    }

out:
    return (result);
}
