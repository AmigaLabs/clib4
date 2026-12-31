/*
 * $Id: stat_lock.c,v 1.1 2006-11-13 09:25:28 clib4devs Exp $
*/

#ifndef _STAT_HEADERS_H
#include "stat_headers.h"
#endif /* _STAT_HEADERS_H */

#ifndef _LOCALE_HEADERS_H
#include "locale_headers.h"
#endif /* _LOCALE_HEADERS_H */

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

/*
 * __lock(): An implementation of Lock() which remembers whether or
 *           not it resolved soft links.
 *
 * With dos.library 53.117 or later, LockTags() looks the name up: it takes
 * names of any length, resolves soft links in the middle of the path and
 * reports one in the last component with ERROR_IS_SOFT_LINK. Older versions
 * send the name to the file system in a BCPL string, which limits it to
 * 255 characters.
 */

static BOOL
lock_tags_keeps_links(void) {
    struct Library *dos_base = (struct Library *) IDOS->Data.LibBase;

    return (BOOL) (dos_base->lib_Version > 53 ||
                   (dos_base->lib_Version == 53 && dos_base->lib_Revision >= 117));
}

BPTR
__lock(
        const char *name,
        const int mode,
        int *link_length,
        char *real_name,
        size_t real_name_size) {
    D_S(struct bcpl_name, bname);
    const size_t name_size = sizeof(bname->name);
    const BOOL use_lock_tags = lock_tags_keeps_links();
    char *new_name = NULL;
    struct DevProc *dvp = NULL;
    BPTR lock = BZERO;
    size_t name_len;
    LONG error;

    assert(name != NULL && link_length != NULL);

    if (real_name != NULL && real_name_size > 0)
        strcpy(real_name, "");

    if (use_lock_tags) {
        lock = LockTags(LK_Name, name, LK_Mode, mode, LK_ResolveSL, FALSE, TAG_DONE);
        if (lock != BZERO || IoErr() != ERROR_IS_SOFT_LINK)
            goto out;
    } else {
        name_len = strlen(name);
        if (name_len >= name_size) {
            SetIoErr(ERROR_LINE_TOO_LONG);
            goto out;
        }

        /* Convert the name into a BCPL string. */
        bname->name[0] = name_len;
        memmove(&bname->name[1], name, name_len);
    }

    while (TRUE) {
        /* Get a handle on the device, volume or assignment name in the path. */
        dvp = GetDeviceProc((STRPTR) name, dvp);
        if (dvp == NULL)
            goto out;

        if (use_lock_tags) {
            /* LockTags() found a soft link in the last component. */
            error = ERROR_IS_SOFT_LINK;
        } else {
            /* Try to obtain a lock on the object. */
            lock = DoPkt(dvp->dvp_Port, ACTION_LOCATE_OBJECT, dvp->dvp_Lock, MKBADDR(bname), mode, 0, 0);
            if (lock != BZERO)
                break;

            error = IoErr();
        }

        if (error == ERROR_OBJECT_NOT_FOUND) {
            /* If this is part of a multi-volume assignment, try the next part. */
            if (FLAG_IS_SET(dvp->dvp_Flags, DVPF_MULTIASSIGN))
                continue;

            /* Not much we can do here... */
            break;
        } else if (error == ERROR_IS_SOFT_LINK) {
            size_t new_name_size = PATH_MAX;
            LONG result;

            /* Provide as much buffer space as possible. */
            if (real_name_size > new_name_size)
                new_name_size = real_name_size;

            /* For soft link resolution we need a temporary buffer to
               let the file system store the resolved path name in. */
            new_name = malloc(new_name_size);
            if (new_name == NULL) {
                SetIoErr(ERROR_NO_FREE_STORE);
                goto out;
            }

            /* Now ask the file system to resolve the entire path. */
            result = ReadSoftLink(dvp->dvp_Port, dvp->dvp_Lock, (STRPTR) name, (STRPTR) new_name, (LONG) new_name_size);
            if (result < 0) {
                /* LockTags() may have found the link in another part of a
                   multi-volume assignment. */
                if (use_lock_tags && FLAG_IS_SET(dvp->dvp_Flags, DVPF_MULTIASSIGN)) {
                    free(new_name);
                    new_name = NULL;
                    continue;
                }

                /* This will return either -1 (resolution error) or -2
                   (buffer too small). We regard both as trouble. */
                SetIoErr(ERROR_INVALID_COMPONENT_NAME);
                goto out;
            }

            assert(result > 0);

            /* Remember the length of the link name. */
            (*link_length) = result;

            /* If the caller supplied a buffer, copy as much of the name
               as possible into it. */
            if (real_name != NULL && real_name_size > 0)
                strlcpy(real_name, new_name, real_name_size);

            /* Finished for now. */
            break;
        } else {
            /* Some other error; ask if the user wants to have another go at it. */
            if (ErrorReport(error, REPORT_LOCK, dvp->dvp_Lock, dvp->dvp_Port) != 0)
                break;
        }

        /* Retry the lookup. */
        FreeDeviceProc(dvp);
        dvp = NULL;
    }

out:

    error = IoErr();

    if (new_name != NULL)
        free(new_name);

    if (dvp != NULL)
        FreeDeviceProc(dvp);

    SetIoErr(error);

    return (lock);
}

/* Whether "name" itself is a soft link: its last component is one, whether or
   not its target exists. Only dos.library 53.117 and later tells that apart
   from a link in the middle of the path; with older versions the answer is
   always FALSE. */
BOOL
__is_soft_link(const char *name) {
    int link_length = -1;
    BPTR lock;

    if (!lock_tags_keeps_links())
        return FALSE;

    lock = __lock(name, SHARED_LOCK, &link_length, NULL, 0);
    UnLock(lock);

    return (BOOL) (link_length > 0);
}

/*
 * TRUE if the last component of 'name' (an AmigaDOS name) is a soft link,
 * whether or not its target exists. It is looked up relative to a lock on
 * the directory that holds it, without following it: LockTags() then fails
 * with ERROR_IS_SOFT_LINK. mkdir() and open() ask this. Needs dos.library 53.117 (LK_ResolveSL); with an
 * older one the answer is always FALSE.
 */
BOOL
__names_soft_link(const char *name) {
    struct Library *dos_base = (struct Library *) IDOS->Data.LibBase;
    const char *base = (const char *) FilePart((STRPTR) name);
    size_t dir_len = (size_t) (base - name);
    char dir_name[PATH_MAX];
    BPTR dir = BZERO;
    BPTR old_dir = BZERO;
    BPTR lock;
    LONG error;

    if (dos_base->lib_Version < 53 || (dos_base->lib_Version == 53 && dos_base->lib_Revision < 117))
        return FALSE;

    if (base[0] == '\0' || dir_len >= sizeof(dir_name))
        return FALSE;

    if (dir_len > 0) {
        memcpy(dir_name, name, dir_len);
        dir_name[dir_len] = '\0';

        dir = Lock((STRPTR) dir_name, SHARED_LOCK);
        if (dir == BZERO)
            return FALSE;

        old_dir = SetCurrentDir(dir);
    }

    lock = LockTags(LK_Name, base, LK_Mode, SHARED_LOCK, LK_ResolveSL, FALSE, TAG_DONE);
    error = IoErr();

    if (dir != BZERO) {
        SetCurrentDir(old_dir);
        UnLock(dir);
    }

    if (lock != BZERO) {
        UnLock(lock);
        return FALSE;
    }

    return (BOOL) (error == ERROR_IS_SOFT_LINK);
}
