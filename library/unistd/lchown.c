/*
 * $Id: unistd_lchown.c,v 1.7 2006-01-08 12:04:27 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#ifndef _STAT_HEADERS_H
#include "stat_headers.h"
#endif /* _STAT_HEADERS_H */

/* lchown() is chown() except on a soft link, where it must act on the
   link itself and never on its target. AmigaOS cannot set metadata on a
   soft link (SetOwnerInfo() on a link changes its target), and lstat()
   reports a link's owner and group as 0. So for a link, a request that
   changes nothing (each ID -1 or 0) succeeds, and any other request fails
   with EOPNOTSUPP, as POSIX allows when a system cannot set the owner of
   a symbolic link.

   A name is only taken for a link where dos.library looks it up itself
   (53.117 or later, as __lock() uses then): only there is a link reported
   for the last component alone. Before that, the file systems report a
   link anywhere in the name, so "linkdir/file", a file reached through a
   linked directory, would look like a link; there lchown() is chown(), as
   it always was. */
static BOOL
last_component_links_known(void) {
    struct Library *dos_base = (struct Library *) IDOS->Data.LibBase;

    return (BOOL) (dos_base->lib_Version > 53 ||
                   (dos_base->lib_Version == 53 && dos_base->lib_Revision >= 117));
}

int
lchown(const char *path_name, uid_t owner, gid_t group) {
    struct name_translation_info path_name_nti;
    const char *name = path_name;
    BPTR file_lock;
    int link_length = -1;
    int result = ERROR;
    struct _clib4 *__clib4 = __CLIB4;

    ENTER();

    SHOWSTRING(path_name);
    SHOWVALUE(owner);
    SHOWVALUE(group);

    assert(path_name != NULL);

    __check_abort_f(__clib4);

    if (path_name == NULL) {
        SHOWMSG("invalid path name");

        __set_errno(EFAULT);
        goto out;
    }

    if (!last_component_links_known())
        goto not_a_link;

    if (__clib4->__unix_path_semantics) {
        /* chown() reports an empty name and the root directory. */
        if (path_name[0] == '\0')
            goto not_a_link;

        if (__translate_unix_to_amiga_path_name(&name, &path_name_nti) != 0)
            goto out;

        if (path_name_nti.is_root)
            goto not_a_link;
    }

    file_lock = __lock(name, SHARED_LOCK, &link_length, NULL, 0);
    if (file_lock != BZERO)
        UnLock(file_lock);

    if (link_length > 0) {
        SHOWMSG("the name is a soft link");

        if ((owner == (uid_t) -1 || owner == 0) && (group == (gid_t) -1 || group == 0)) {
            result = OK;
        } else {
            SHOWMSG("cannot change the owner of a soft link");

            __set_errno(EOPNOTSUPP);
        }

        goto out;
    }

not_a_link:

    /* Not a soft link, or not there at all: chown() does the rest and
       reports the error, if any. */
    result = chown(path_name, owner, group);

out:

    RETURN(result);
    return (result);
}
