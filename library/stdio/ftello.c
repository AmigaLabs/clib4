/*
 * $Id: stdio_ftello.c,v 1.2 2006-01-08 12:04:24 clib4devs Exp $
*/

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

off_t
ftello(FILE *stream) {
    off_t result;

    ENTER();

    if (stream != NULL)
        __check_abort_f(__CLIB4);

    result = ftello64(stream);

    LEAVE();

    return result;
}
