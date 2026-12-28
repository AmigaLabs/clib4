/*
 * $Id: string_strnstr.c,v 1.0 2021-03-09 12:04:27 clib4devs Exp $
*/

#ifndef _STRING_HEADERS_H
#include "string_headers.h"
#endif /* _STRING_HEADERS_H */

char *
strnstr(const char *src, const char *sub, size_t len)
{
    if (*sub == '\0')
        return (char *)src;

    // Keep len as the remaining byte limit at each starting position.
    for (; len > 0 && *src != '\0'; ++src, --len) {
        size_t i = 0;

        while (i < len && sub[i] != '\0' && src[i] == sub[i])
            ++i;

        if (sub[i] == '\0')
            return (char *)src;
    }

    return NULL;
}
