/*
 * $Id: resource_setrlimit.c,v 1.2 2006-07-28 14:37:27 clib4devs Exp $
*/

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#include <sys/resource.h>

/* AmigaOS has no limits that could be set for a program, so the only ones
 * accepted are those that getrlimit() returns. */
int
setrlimit(int resource, const struct rlimit *rlp) {
    struct rlimit now;
    int ret = -1;

    ENTER();

    SHOWVALUE(resource);
    SHOWPOINTER(rlp);

    if (rlp == NULL) {
        __set_errno(EFAULT);
        goto out;
    }

    /* Fails with EINVAL for an unknown resource */
    if (getrlimit(resource, &now) != 0)
        goto out;

    if (rlp->rlim_cur > rlp->rlim_max) {
        __set_errno(EINVAL);
        goto out;
    }

    if (rlp->rlim_cur != now.rlim_cur || rlp->rlim_max != now.rlim_max) {
        __set_errno(EPERM);
        goto out;
    }

    ret = 0;

    out:

    RETURN(ret);
    return (ret);
}
