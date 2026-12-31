/*
 * $Id: usergroup_group_list.c,v 1.0 2026-12-24 12:00:00 clib4devs Exp $
 *
 * The supplementary groups a program has set.
 *
 * usergroup.library accepts setgroups() and initgroups(), returns 0 and
 * changes nothing: its getgroups() goes on with the list from the group
 * database. So what a program sets is noted here, and getgroups() returns it.
 * It is information only, as AmigaOS checks no permissions by it, and the
 * programs this one starts do not get it.
 */

#ifndef _USERGROUP_HEADERS_H
#include "usergroup_headers.h"
#endif /* _USERGROUP_HEADERS_H */

#include <limits.h>
#include <exec/lists.h>

#include "group_list.h"

struct group_list {
    struct MinNode node;
    struct _clib4 *clib4;
    int count;
    gid_t groups[NGROUPS_MAX];
};

/* Those of all programs that have set one */
static struct MinList lists;
static struct SignalSemaphore lists_lock;

void
__group_lists_init(void) {
    NewMinList(&lists);
    InitSemaphore(&lists_lock);
}

void
__group_lists_exit(void) {
    struct group_list *list;

    while ((list = (struct group_list *) RemHead((struct List *) &lists)) != NULL)
        FreeVec(list);
}

/* With lists_lock */
static struct group_list *
find_group_list(struct _clib4 *__clib4) {
    struct group_list *list;

    for (list = (struct group_list *) lists.mlh_Head; list->node.mln_Succ != NULL; list = (struct group_list *) list->node.mln_Succ) {
        if (list->clib4 == __clib4)
            return list;
    }
    return NULL;
}

BOOL
__set_group_list(struct _clib4 *__clib4, int count, const gid_t *groups) {
    struct group_list *list;
    int i;

    ObtainSemaphore(&lists_lock);
    list = find_group_list(__clib4);
    if (list == NULL) {
        list = AllocVecTags(sizeof(*list), AVT_Type, MEMF_SHARED, TAG_DONE);
        if (list != NULL) {
            list->clib4 = __clib4;
            AddTail((struct List *) &lists, (struct Node *) list);
        }
    }
    if (list != NULL) {
        for (i = 0; i < count; i++)
            list->groups[i] = groups[i];
        list->count = count;
    }
    ReleaseSemaphore(&lists_lock);

    return (BOOL) (list != NULL);
}

int
__get_group_list(struct _clib4 *__clib4, gid_t *groups) {
    struct group_list *list;
    int i, count = -1;

    ObtainSemaphore(&lists_lock);
    list = find_group_list(__clib4);
    if (list != NULL) {
        count = list->count;
        for (i = 0; i < count; i++)
            groups[i] = list->groups[i];
    }
    ReleaseSemaphore(&lists_lock);

    return count;
}

void
__forget_group_list(struct _clib4 *__clib4) {
    struct group_list *list;

    ObtainSemaphore(&lists_lock);
    list = find_group_list(__clib4);
    if (list != NULL)
        Remove((struct Node *) list);
    ReleaseSemaphore(&lists_lock);

    if (list != NULL)
        FreeVec(list);
}
