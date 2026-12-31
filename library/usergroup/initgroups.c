/*
 * $Id: usergroup_initgroups.c,v 1.5 2006-01-08 12:04:27 clib4devs Exp $
*/

#ifndef _USERGROUP_HEADERS_H
#include "usergroup_headers.h"
#endif /* _USERGROUP_HEADERS_H */

#include <limits.h>
#include <string.h>

#include "group_list.h"

/* basegroup, then the groups that have the user as a member, as many as fit.
 * This reads the group database from its start, so a getgrent() loop of the
 * program does not go on where it was. */
static int
read_groups(struct _clib4 *__clib4, const char *name, gid_t basegroup, gid_t *groups) {
    const struct group *entry;
    char **member;
    int count = 0, i;

    groups[count++] = basegroup;

    if (!__ensure_usergroup_library(__clib4))
        return count;

    /* The entry is the library's own memory: no other call in between */
    if (__clib4->usergroup_lock != NULL)
        ObtainSemaphore(__clib4->usergroup_lock);

    __setgrent();
    while (count < NGROUPS_MAX && (entry = __getgrent()) != NULL) {
        for (member = entry->gr_mem; member != NULL && *member != NULL; member++) {
            if (strcmp(*member, name) == 0)
                break;
        }
        if (member == NULL || *member == NULL)
            continue;
        for (i = 0; i < count && groups[i] != (gid_t) entry->gr_gid; i++)
            ;
        if (i == count)
            groups[count++] = (gid_t) entry->gr_gid;
    }
    __endgrent();

    if (__clib4->usergroup_lock != NULL)
        ReleaseSemaphore(__clib4->usergroup_lock);

    return count;
}

int
initgroups(const char *name, gid_t basegroup) {
    struct _clib4 *__clib4 = __CLIB4;
    gid_t groups[NGROUPS_MAX];
    int result = ERROR, count, saved_errno;

    ENTER();

    SHOWSTRING(name);
    SHOWVALUE(basegroup);

    assert(name != NULL);

    if (name == NULL) {
        SHOWMSG("invalid name");

        __set_errno(EFAULT);
        goto out;
    }

    /* usergroup.library accepts the call but keeps no list (group_list.c) */
    if (__ensure_usergroup_library(__clib4) && __initgroups((STRPTR) name, (LONG) basegroup) != 0)
        goto out;

    /* The end of the group database can be an error to usergroup.library */
    saved_errno = __get_errno();
    count = read_groups(__clib4, name, basegroup, groups);
    __set_errno_r(__clib4, saved_errno);

    if (!__set_group_list(__clib4, count, groups)) {
        __set_errno_r(__clib4, ENOMEM);
        goto out;
    }

    result = OK;

out:

    __check_abort();

    RETURN(result);
    return (result);
}
