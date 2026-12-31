/*
 * $Id: usergroup_group_list.h,v 1.0 2026-12-24 12:00:00 clib4devs Exp $
 *
 * The supplementary groups a program has set. See group_list.c.
 */

#ifndef _USERGROUP_GROUP_LIST_H
#define _USERGROUP_GROUP_LIST_H

#include <sys/types.h>

struct _clib4;

/* Once, when the library starts, and when it goes */
void __group_lists_init(void);
void __group_lists_exit(void);

/* The program's list from now on, at most NGROUPS_MAX groups. FALSE without memory for it. */
BOOL __set_group_list(struct _clib4 *__clib4, int count, const gid_t *groups);

/* Copies the list to groups (NGROUPS_MAX of them) and returns their number, or -1 if the program has set none */
int __get_group_list(struct _clib4 *__clib4, gid_t *groups);

/* When the program starts and when it ends */
void __forget_group_list(struct _clib4 *__clib4);

#endif /* _USERGROUP_GROUP_LIST_H */
