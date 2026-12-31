/*
 * $Id: usergroup_getgroups.c,v 1.5 2006-01-08 12:04:27 clib4devs Exp $
*/

#ifndef _USERGROUP_HEADERS_H
#include "usergroup_headers.h"
#endif /* _USERGROUP_HEADERS_H */

#include <limits.h>

#include "group_list.h"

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

    {
        /* POSIX: a size of 0 asks for the number of groups and leaves the
           array alone; a smaller size than that number is EINVAL. So the
           whole list is read first, into a buffer of our own. */
        LONG all[MAX_GROUPS];
        gid_t own[NGROUPS_MAX];
        int count = __get_group_list(__CLIB4, own);
        BOOL is_own = (BOOL) (count >= 0);

        /* None set by the program: the one of usergroup.library. Without it there is none. */
        if (!is_own)
            count = __ensure_usergroup_library(__CLIB4) ? __getgroups(MAX_GROUPS, all) : 0;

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
                groups[i] = is_own ? own[i] : (gid_t) all[i];
        }

        result = count;
    }

out:

    __check_abort();

    RETURN(result);
    return (result);
}
