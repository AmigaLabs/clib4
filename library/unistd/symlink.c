/*
 * $Id: unistd_symlink.c,v 1.8 2006-01-29 09:17:00 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

/*
 * An empty target names the directory that holds the link (the Unix "."),
 * and SmartFilesystem stores it as is; ram-handler refuses it with
 * ERROR_INVALID_COMPONENT_NAME. The same directory as a relative name is
 * "/" followed by its own name; in a volume's root directory, which has no
 * parent to go through, it is the volume ("Volume:").
 *
 * Puts that name in 'target' and returns TRUE, or returns FALSE with
 * IoErr() set if the directory cannot be named.
 */
static BOOL
own_directory_name(const char *link_name, char *target, size_t target_size) {
    size_t dir_len = (size_t) ((const char *) PathPart((STRPTR) link_name) - link_name);
    char dir_name[PATH_MAX];
    char full_name[PATH_MAX];
    const char *last;
    BPTR dir;
    BOOL ok;

    if (dir_len >= sizeof(dir_name)) {
        SetIoErr(ERROR_LINE_TOO_LONG);
        return FALSE;
    }

    memcpy(dir_name, link_name, dir_len);
    dir_name[dir_len] = '\0';

    /* An empty name locks the current directory. */
    dir = Lock((STRPTR) dir_name, SHARED_LOCK);
    if (dir == BZERO)
        return FALSE;

    ok = NameFromLock(dir, (STRPTR) full_name, sizeof(full_name));
    UnLock(dir);
    if (!ok)
        return FALSE;

    last = (const char *) FilePart((STRPTR) full_name);
    if (last[0] == '\0') {
        /* The root directory: "Volume:". */
        if (strlen(full_name) >= target_size) {
            SetIoErr(ERROR_LINE_TOO_LONG);
            return FALSE;
        }
        strcpy(target, full_name);
    } else {
        if (strlen(last) + 2 > target_size) {
            SetIoErr(ERROR_LINE_TOO_LONG);
            return FALSE;
        }
        target[0] = '/';
        strcpy(&target[1], last);
    }

    return TRUE;
}

int
symlink(const char *actual_path, const char *symbolic_path) {
    struct name_translation_info actual_path_name_nti;
    struct name_translation_info symbolic_path_name_nti;
    int result = ERROR;
    LONG status;
    struct _clib4 *__clib4 = __CLIB4;

    ENTER();

    SHOWSTRING(actual_path);
    SHOWSTRING(symbolic_path);

    assert(actual_path != NULL && symbolic_path != NULL);

    __check_abort_f(__clib4);

    if (actual_path == NULL || symbolic_path == NULL) {
        SHOWMSG("invalid parameters");

        __set_errno(EFAULT);
        goto out;
    }

    if (__clib4->__unix_path_semantics) {
        if (actual_path[0] == '\0' || symbolic_path[0] == '\0') {
            SHOWMSG("no name given");

            __set_errno(ENOENT);
            goto out;
        }

        if (__translate_unix_to_amiga_path_name(&actual_path, &actual_path_name_nti) != 0)
            goto out;

        if (__translate_unix_to_amiga_path_name(&symbolic_path, &symbolic_path_name_nti) != 0)
            goto out;

        if (actual_path_name_nti.is_root || symbolic_path_name_nti.is_root) {
            __set_errno(EACCES);
            goto out;
        }
    }

    SHOWMSG("trying to make that link");

    status = MakeLink((STRPTR) symbolic_path, (APTR) actual_path, LINK_SOFT);
    if (status == DOSFALSE && actual_path[0] == '\0' && IoErr() == ERROR_INVALID_COMPONENT_NAME) {
        char own_directory[PATH_MAX];

        SHOWMSG("empty target refused; naming the directory instead");

        if (own_directory_name(symbolic_path, own_directory, sizeof(own_directory)))
            status = MakeLink((STRPTR) symbolic_path, (APTR) own_directory, LINK_SOFT);
    }

    if (status == DOSFALSE) {
        SHOWMSG("that didn't work");

        __set_errno(__translate_io_error_to_errno(IoErr()));
        goto out;
    }

    result = OK;

out:

    RETURN(result);
    return (result);
}
