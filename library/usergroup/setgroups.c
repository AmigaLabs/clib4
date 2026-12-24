/*
 * $Id: usergroup_setgroups.c,v 1.5 2006-01-08 12:04:27 clib4devs Exp $
*/

#ifndef _USERGROUP_HEADERS_H
#include "usergroup_headers.h"
#endif /* _USERGROUP_HEADERS_H */

#include <limits.h>

#include "group_list.h"

int setgroups(int ngroups, const gid_t *groups) {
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

    if (ngroups < 0 || ngroups > NGROUPS_MAX) {
        SHOWMSG("invalid number of groups");

        __set_errno(EINVAL);
        goto out;
    }

    /* usergroup.library accepts the list but does not keep it (group_list.c) */
    if (ngroups > 0 && __ensure_usergroup_library(__CLIB4) && __setgroups(ngroups, (LONG *) groups) != 0)
        goto out;

    if (!__set_group_list(__CLIB4, ngroups, groups)) {
        __set_errno(ENOMEM);
        goto out;
    }

    result = OK;

out:

    __check_abort();

    RETURN(result);
    return (result);
}
