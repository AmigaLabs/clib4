/*
 * $Id: usergroup_getgroups.c,v 1.5 2006-01-08 12:04:27 clib4devs Exp $
*/

#ifndef _USERGROUP_HEADERS_H
#include "usergroup_headers.h"
#endif /* _USERGROUP_HEADERS_H */

/* The most groups read from usergroup.library in one call. */
#define MAX_GROUPS 256

int getgroups(int ngroups, gid_t *groups) {
    int result = ERROR;

    ENTER();

    SHOWVALUE(ngroups);
    SHOWPOINTER(groups);

    assert(ngroups == 0 || groups != NULL);

    if (ngroups != 0 && groups == NULL) {
        SHOWMSG("invalid groups parameter");

        __set_errno(EFAULT);
        goto out;
    }

    if (ngroups < 0) {
        SHOWMSG("negative size");

        __set_errno(EINVAL);
        goto out;
    }

    /* Without usergroup.library there is no supplementary group list. */
    if (!__ensure_usergroup_library(__CLIB4)) {
        result = 0;
        goto out;
    }

    {
        /* POSIX: a size of 0 asks for the number of groups and leaves the
           array alone; a smaller size than that number is EINVAL. So the
           whole list is read first, into a buffer of our own. */
        LONG all[MAX_GROUPS];
        int count = __getgroups(MAX_GROUPS, all);

        if (count < 0)
            goto out;

        if (ngroups > 0) {
            int i;

            if (count > ngroups) {
                SHOWMSG("the array is too small");

                __set_errno(EINVAL);
                goto out;
            }

            for (i = 0; i < count; i++)
                groups[i] = (gid_t) all[i];
        }

        result = count;
    }

out:

    __check_abort();

    RETURN(result);
    return (result);
}
