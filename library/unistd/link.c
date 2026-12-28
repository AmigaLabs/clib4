/*
 * $Id: unistd_link.c,v 1.8 2006-01-08 12:04:27 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

/*
 * TRUE if 'name' (an AmigaDOS name) is an entry of the root directory of the
 * RAM disk, or that directory itself. ram-handler (54.24 at least) crashes,
 * and takes the RAM disk with it, when a hard link is made there, wherever
 * the link points; in any other directory of the RAM disk it makes the link.
 */
static BOOL
in_ram_disk_root(const char *name) {
    char dir_name[PATH_MAX];
    size_t len = strlen(name);
    struct InfoData *info;
    BPTR dir, parent;
    BOOL result = FALSE;

    if (len >= sizeof(dir_name))
        return FALSE;

    strcpy(dir_name, name);

    /* "name/" is "name", but "name//" is the directory that holds it. */
    if (len > 1 && dir_name[len - 1] == '/' && dir_name[len - 2] != '/' && dir_name[len - 2] != ':')
        dir_name[len - 1] = '\0';

    *(char *) FilePart((STRPTR) dir_name) = '\0';

    /* An empty name locks the current directory. */
    dir = Lock((STRPTR) dir_name, SHARED_LOCK);
    if (dir == BZERO)
        return FALSE;

    parent = ParentDir(dir);
    if (parent != BZERO) {
        UnLock(parent);
    } else {
        info = AllocDosObject(DOS_INFODATA, NULL);
        if (info != NULL) {
            if (Info(dir, info))
                result = (BOOL) (info->id_DiskType == ID_RAM_DISK);

            FreeDosObject(DOS_INFODATA, info);
        }
    }

    UnLock(dir);

    return result;
}

int
link(const char *existing_path, const char *new_path) {
    struct name_translation_info existing_path_name_nti;
    struct name_translation_info new_path_name_nti;
    BPTR existing_path_lock = BZERO;
    int result = ERROR;
    LONG status;
    struct _clib4 *__clib4 = __CLIB4;

    ENTER();

    SHOWSTRING(existing_path);
    SHOWSTRING(new_path);

    assert(existing_path != NULL && new_path != NULL);

    __check_abort_f(__clib4);

    if (existing_path == NULL || new_path == NULL) {
        SHOWMSG("invalid parameters");

        __set_errno(EFAULT);
        goto out;
    }

    if (__clib4->__unix_path_semantics) {
        if (existing_path[0] == '\0' || new_path[0] == '\0') {
            SHOWMSG("no name given");

            __set_errno(ENOENT);
            goto out;
        }

        if (__translate_unix_to_amiga_path_name(&existing_path, &existing_path_name_nti) != 0)
            goto out;

        if (__translate_unix_to_amiga_path_name(&new_path, &new_path_name_nti) != 0)
            goto out;

        if (existing_path_name_nti.is_root || new_path_name_nti.is_root) {
            __set_errno(EACCES);
            goto out;
        }
    }

    D(("trying to get a lock on '%s'", existing_path));

    existing_path_lock = Lock((STRPTR) existing_path, SHARED_LOCK);
    if (existing_path_lock == BZERO) {
        SHOWMSG("that didn't work");

        __set_errno(__translate_access_io_error_to_errno(IoErr()));
        goto out;
    }

    if (in_ram_disk_root(new_path)) {
        BPTR new_path_lock = Lock((STRPTR) new_path, SHARED_LOCK);

        SHOWMSG("no hard links in the root directory of the RAM disk");

        if (new_path_lock != BZERO) {
            UnLock(new_path_lock);
            __set_errno(EEXIST);
        } else {
            __set_errno(EPERM);
        }
        goto out;
    }

    D(("trying to make a link named '%s'", new_path));

    status = MakeLink((STRPTR) new_path, (APTR) existing_path_lock, LINK_HARD);
    if (status == DOSFALSE) {
        SHOWMSG("that didn't work");

        __set_errno(__translate_io_error_to_errno(IoErr()));
        goto out;
    }

    result = OK;

out:

    if (existing_path_lock != BZERO)
        UnLock(existing_path_lock);

    RETURN(result);
    return (result);
}
