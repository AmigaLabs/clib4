/*
 * $Id: usergroup_tcgetpgrp.c,v 1.0 2022-02-16 18:17:00 clib4devs Exp $
*/

#ifndef _USERGROUP_HEADERS_H
#include "usergroup_headers.h"
#endif /* _USERGROUP_HEADERS_H */

/* On AmigaOS4 we don't have terminal foreground process group
 * So return getpgrp value
 */
pid_t
tcgetpgrp(int fildes) {
    pid_t result = -1;
    struct _clib4 *__clib4 = __CLIB4;

    ENTER();

    /* A terminal's foreground process group is the program's own: there
       is no job control */
    if (__get_file_descriptor(__clib4, fildes) == NULL) {
        __set_errno_r(__clib4, EBADF);
        goto out;
    }
    if (!isatty(fildes)) {
        __set_errno_r(__clib4, ENOTTY);
        goto out;
    }

    CHECK_USERGROUP_LIBRARY(0);

    result = __getpgrp();

out:

    __check_abort();

    RETURN(result);
    return (result);
}
