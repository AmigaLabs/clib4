/*
 * $Id: unistd_ttyname.c,v 1.5 2006-09-25 14:05:31 clib4devs Exp $
*/

#ifndef    _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

char *
ttyname(int file_descriptor) {
    struct _clib4 *__clib4 = __CLIB4;

    ENTER();

    int error = ttyname_r(file_descriptor, __clib4->tty_file_name, sizeof(__clib4->tty_file_name));

    if (error != 0) {
        /* ttyname_r() returns the error; ttyname() sets errno */
        __set_errno_r(__clib4, error);
        RETURN(NULL);
        return NULL;
    }

    RETURN(__clib4->tty_file_name);
    return (__clib4->tty_file_name);
}
