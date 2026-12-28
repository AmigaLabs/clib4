/*
 * $Id: usergroup_tcgetpgrp.c,v 1.0 2022-02-16 18:17:00 clib4devs Exp $
*/

#ifndef _USERGROUP_HEADERS_H
#include "usergroup_headers.h"
#endif /* _USERGROUP_HEADERS_H */

/* On AmigaOS4 we don't have terminal foreground process group
 * So use setgid
 */

int tcsetpgrp(int filedes, pid_t pgrp) {
    int result = -1;
    struct _clib4 *__clib4 = __CLIB4;

    ENTER();

    /* There is no job control: on a terminal, the program's own process
       group is the only one it can make the foreground group. */
    if (__get_file_descriptor(__clib4, filedes) == NULL) {
        __set_errno_r(__clib4, EBADF);
        goto out;
    }
    if (!isatty(filedes)) {
        __set_errno_r(__clib4, ENOTTY);
        goto out;
    }
    if (pgrp < 0) {
        __set_errno_r(__clib4, EINVAL);
        goto out;
    }
    if (pgrp != tcgetpgrp(filedes)) {
        __set_errno_r(__clib4, EPERM);
        goto out;
    }

    result = 0;

out:

    RETURN(result);
    return (result);
}