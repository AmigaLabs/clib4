/*
 * $Id: stat_utimensat.c,v 2.0 2023-05-26 12:04:24 clib4devs Exp $
*/

#ifndef _STAT_HEADERS_H
#include "stat_headers.h"
#endif /* _STAT_HEADERS_H */

#ifndef _STRING_HEADERS_H
#include "string_headers.h"
#endif /* _STRING_HEADERS_H */

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

/* AmigaDOS keeps one date per file, the date of its last change: that is
 * what times[1] (the modification time) sets. There is no access time to
 * set, so times[0] is only checked for a valid value.
 *
 * times[1].tv_nsec may be UTIME_NOW (the current time) or UTIME_OMIT (no
 * change); times == NULL is UTIME_NOW for both. */

/* What to do with the file's date */
enum date_action {
    DATE_SET,   /* set it to the DateStamp given (the current time for UTIME_NOW) */
    DATE_KEEP   /* leave it: the call only checks that the file is there */
};

static BOOL
valid_nsec(long nsec) {
    return (nsec == UTIME_NOW || nsec == UTIME_OMIT || (nsec >= 0 && nsec < 1000000000L));
}

/* TRUE where dos.library reports a soft link for the last component of a
 * name alone (53.117 or later, the LockTags() path of __lock()); before
 * that a link anywhere in the name is reported. */
static BOOL
last_component_links_known(void) {
    struct Library *dos_base = (struct Library *) IDOS->Data.LibBase;

    return (BOOL) (dos_base->lib_Version > 53 ||
                   (dos_base->lib_Version == 53 && dos_base->lib_Revision >= 117));
}

/* TRUE if the last component of 'name' is a soft link, dangling or not. */
static BOOL
is_soft_link(const char *name) {
    int link_length = -1;
    BPTR lock;

    if (!last_component_links_known())
        return FALSE;

    lock = __lock(name, SHARED_LOCK, &link_length, NULL, 0);
    if (lock != BZERO)
        UnLock(lock);

    return (BOOL) (link_length > 0);
}

/* Set the date of 'name' (an AmigaDOS name, relative to the current
 * directory) or, for DATE_KEEP, check that it is there. 0 or -1 with errno.
 *
 * With 'nofollow' (AT_SYMLINK_NOFOLLOW), a soft link is not followed. AmigaOS
 * keeps no date of a link's own that can be set, and SetDate() would change
 * the target: asking for no change succeeds, anything else fails with
 * EOPNOTSUPP, as lchown() does for the owner. */
static int
date_by_name(struct _clib4 *__clib4, const char *name, enum date_action action, const struct DateStamp *ds, BOOL nofollow) {
    BPTR lock;

    if (nofollow && is_soft_link(name)) {
        if (action == DATE_KEEP)
            return 0;
        __set_errno_r(__clib4, EOPNOTSUPP);
        return -1;
    }

    if (action != DATE_KEEP) {
        if (SetDate(name, ds))
            return 0;
        __set_errno_r(__clib4, __translate_io_error_to_errno(IoErr()));
        return -1;
    }

    /* Nothing to change: the name must still lead to something. */
    lock = Lock(name, SHARED_LOCK);
    if (lock == BZERO) {
        __set_errno_r(__clib4, __translate_io_error_to_errno(IoErr()));
        return -1;
    }
    UnLock(lock);
    return 0;
}

int
utimensat(int fd, const char *path, const struct timespec times[2], int flags) {
    ENTER();

    SHOWVALUE(fd);
    struct _clib4 *__clib4 = __CLIB4;
    int result = -1;
    struct DateStamp ds0;
    enum date_action action = DATE_SET;

    __check_abort_f(__clib4);

    if (times != NULL && (!valid_nsec(times[0].tv_nsec) || !valid_nsec(times[1].tv_nsec))) {
        __set_errno_r(__clib4, EINVAL);
        goto out;
    }

    /*
     * EFAULT times pointed to an invalid address; or, dirfd was AT_FDCWD, and pathname is NULL or an invalid address.
    */
    if (fd == AT_FDCWD && path == NULL) {
        __set_errno_r(__clib4, EFAULT);
        goto out;
    }

    /*
     * EINVAL pathname is NULL, dirfd is not AT_FDCWD, and flags contains AT_SYMLINK_NOFOLLOW.
     */
    if (path == NULL && fd != AT_FDCWD && FLAG_IS_SET(flags, AT_SYMLINK_NOFOLLOW)) {
        __set_errno_r(__clib4, EINVAL);
        goto out;
    }

    /*
     * ENAMETOOLONG (utimensat()) pathname is too long.
     */
    if (path != NULL && strlen(path) > PATH_MAX) {
        __set_errno_r(__clib4, ENAMETOOLONG);
        goto out;
    }

    if (times == NULL || times[1].tv_nsec == UTIME_NOW) {
        DateStamp(&ds0);
    } else if (times[1].tv_nsec == UTIME_OMIT) {
        action = DATE_KEEP;
    } else {
        struct timeval tv1;

        TIMESPEC_TO_TIMEVAL(&tv1, &times[1]);

        /* debug.h defines DEBUG in every build, as 0 in a release one, so
           "#ifdef" would trace (and, with localtime(), overwrite the
           caller's static struct tm) on every call. */
#if DEBUG
        char tmbuf[64] = {0}, buf[64] = {0};
        time_t nowtime;
        struct tm nowtm;
        nowtime = tv1.tv_sec;
        localtime_r(&nowtime, &nowtm);
        strftime(tmbuf, sizeof tmbuf, "%Y-%m-%d %H:%M:%S", &nowtm);
        snprintf(buf, sizeof buf, "%s.%06ld", tmbuf, tv1.tv_usec);
        D(("%s\n", buf));
#endif

        if (CANNOT __convert_time_to_datestamp(tv1.tv_sec, &ds0)) {
            SHOWMSG("time conversion to datestamp failed");
            __set_errno_r(__clib4, EINVAL);
            goto out;
        }
    }

    if (path != NULL) {
        BOOL absolute = FALSE;
        struct name_translation_info path_name_nti;

        /* Check for relative path */
        if (__clib4->__unix_path_semantics) {
            if (path[0] == '/')
                absolute = TRUE;

            if (__translate_unix_to_amiga_path_name(&path, &path_name_nti) != 0)
                goto out;
        }
        else {
            if (strchr(path, ':') != NULL)
                absolute = TRUE;
        }

        if (absolute || fd == AT_FDCWD) {
            result = date_by_name(__clib4, path, action, &ds0, FLAG_IS_SET(flags, AT_SYMLINK_NOFOLLOW));
        } else {
            /* A relative name is looked up in the directory dirfd refers
               to: made the current directory of this process for the call
               (each thread is a process of its own, so no other thread
               sees it). */
            struct fd *dir = __get_file_descriptor(__clib4, fd);
            BPTR old_dir;

            /*
             * EBADF  (utimensat()) pathname is relative but dirfd is neither AT_FDCWD nor a valid file descriptor.
             */
            if (dir == NULL) {
                __set_errno_r(__clib4, EBADF);
                goto out;
            }

            __fd_lock(dir);

            if (FLAG_IS_CLEAR(dir->fd_Flags, FDF_IS_DIRECTORY)) {
                __fd_unlock(dir);
                __set_errno_r(__clib4, ENOTDIR);
                goto out;
            }

            old_dir = SetCurrentDir(__resolve_fd_file(dir));
            result = date_by_name(__clib4, path, action, &ds0, FLAG_IS_SET(flags, AT_SYMLINK_NOFOLLOW));
            SetCurrentDir(old_dir);

            __fd_unlock(dir);
        }
    }
    else {
        /* futimens(): the file the descriptor refers to, by its full name
           (the name alone would be looked up in the current directory). */
        struct fd *fildes = __get_file_descriptor(__clib4, fd);
        char *name;
        BOOL named;

        if (fildes == NULL) {
            __set_errno_r(__clib4, EBADF);
            goto out;
        }

        __fd_lock(fildes);

        /* A pipe or a socket keeps no dates (fstat() gives the current
           time): there is nothing to change. */
        if (FLAG_IS_SET(fildes->fd_Flags, FDF_PIPE) || FLAG_IS_SET(fildes->fd_Flags, FDF_IS_SOCKET)) {
            __fd_unlock(fildes);
            result = 0;
            goto out;
        }

        name = __malloc_r(__clib4, PATH_MAX + 1);
        if (name == NULL) {
            __fd_unlock(fildes);
            __set_errno_r(__clib4, ENOMEM);
            goto out;
        }

        /* A directory descriptor holds a lock, not a file handle */
        if (FLAG_IS_SET(fildes->fd_Flags, FDF_IS_DIRECTORY))
            named = NameFromLock(__resolve_fd_file(fildes), name, PATH_MAX + 1);
        else
            named = NameFromFH(__resolve_fd_file(fildes), name, PATH_MAX + 1);

        __fd_unlock(fildes);

        if (named) {
            SHOWSTRING(name);
            result = date_by_name(__clib4, name, action, &ds0, FALSE);
        } else {
            __set_errno_r(__clib4, __translate_io_error_to_errno(IoErr()));
        }

        __free_r(__clib4, name);
    }

out:
    RETURN(result);
    return (result);
}
