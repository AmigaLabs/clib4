/*
 * $Id: stdio_rename.c,v 1.10 2006-01-08 12:04:25 clib4devs Exp $
*/

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

int rename(const char *oldname, const char *newname) {
    struct name_translation_info old_nti;
    struct name_translation_info new_nti;
    int result = ERROR;
    int error;
    struct _clib4 *__clib4 = __CLIB4;

    ENTER();

    SHOWSTRING(oldname);
    SHOWSTRING(newname);

    assert(oldname != NULL && newname != NULL);

    __check_abort_f(__clib4);

    if (oldname == NULL || newname == NULL) {
        SHOWMSG("invalid parameters");

        __set_errno(EFAULT);
        goto out;
    }

    if (__clib4->__unix_path_semantics) {
        if (oldname[0] == '\0' || newname[0] == '\0') {
            SHOWMSG("no name given");

            __set_errno(ENOENT);
            goto out;
        }

        if (__translate_unix_to_amiga_path_name(&oldname, &old_nti) != 0)
            goto out;

        if (__translate_unix_to_amiga_path_name(&newname, &new_nti) != 0)
            goto out;

        if (old_nti.is_root || new_nti.is_root) {
            __set_errno(EACCES);
            goto out;
        }
    }

    /* If newname and oldname are identical return OK */
    if (strcmp(oldname, newname) == 0) {
        D(("Oldname '%s' is identical to '%s'", oldname, newname));
        result = OK;
        goto out;
    }

    D(("renaming '%s' to '%s'", oldname, newname));

    /* POSIX: an existing new name is replaced, also with the default path
       semantics, and an entry without write permission can be renamed. */
    error = __replace_object((STRPTR) oldname, (STRPTR) newname);
    if (error != 0) {
        SHOWMSG("that didn't work");

        __set_errno(error);
        goto out;
    }

    result = OK;

out:

    RETURN(result);
    return (result);
}
