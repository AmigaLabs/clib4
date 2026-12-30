/*
 * $Id: stdio_fseeko.c,v 1.2 2006-01-08 12:04:24 clib4devs Exp $
*/

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

int
fseeko(FILE *stream, off_t offset, int wherefrom) {
    int result;

    ENTER();

    result = fseeko64(stream, offset, wherefrom);

    RETURN(result);
    return result;
}
