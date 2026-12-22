/*
 * $Id: usergroup_getpwnam_r.c,v 1.0 2023-04-13 12:04:27 clib4devs Exp $
*/

#ifndef _USERGROUP_HEADERS_H
#include "usergroup_headers.h"
#endif /* _USERGROUP_HEADERS_H */

#ifndef _STRING_HEADERS_H
#include "string_headers.h"
#endif /* _STRING_HEADERS_H */

/* Store one string at *next, within end; NULL stays NULL. */
static BOOL
copy_string(char **to, const char *from, char **next, const char *end) {
    size_t len;

    if (from == NULL) {
        *to = NULL;
        return TRUE;
    }

    len = strlen(from) + 1;
    if (len > (size_t) (end - *next))
        return FALSE;

    memcpy(*next, from, len);
    *to = *next;
    (*next) += len;

    return TRUE;
}

/* The reentrant forms of getpwnam() and getpwuid(): they ask
   usergroup.library, as getpwnam() and getpwuid() do, and copy the entry
   into the caller's pw and buffer. The library's result is static, so the
   call and the copy are made under usergroup_lock: two threads using the
   reentrant calls do not overwrite each other's entry.

   POSIX: 0 with *result == pw when found, 0 with *result == NULL when there
   is no such user, an error number (with *result == NULL) otherwise; ERANGE
   when buffer is too small for the strings. */
int
__getpw_r(const char *name, uid_t uid, struct passwd *pw, char *buffer, size_t bufsize, struct passwd **result) {
    struct _clib4 *__clib4 = __CLIB4;
    struct passwd *entry;
    char *next = buffer;
    const char *end = buffer + bufsize;
    int error = 0;
    int saved_errno, lookup_error;
    BOOL reports_errno;

    if (result == NULL)
        return EINVAL;

    *result = NULL;

    if (pw == NULL || (buffer == NULL && bufsize > 0))
        return EINVAL;

    if (!__ensure_usergroup_library(__clib4))
        return ENOSYS;

    ObtainSemaphore(__clib4->usergroup_lock);

    /* usergroup.library reports a failure in the errno it was given when
       it was set up (open_usergroup_library()): the main process's. There,
       errno is cleared for the call, so that a NULL result tells "no such
       user" (no error, or one of the codes that mean it) from a failure of
       the library, such as running out of memory or a users file it cannot
       read; then the caller's errno is put back. A thread has an errno of
       its own, which the library does not write: there a NULL result is
       "no such user", as before. */
    reports_errno = (&errno == &__clib4->_errno);
    saved_errno = errno;
    if (reports_errno)
        errno = 0;
    entry = (name != NULL) ? __getpwnam((STRPTR) name) : __getpwuid((LONG) uid);
    lookup_error = reports_errno ? errno : 0;
    errno = saved_errno;

    if (entry == NULL) {
        if (lookup_error != 0 && lookup_error != ENOENT && lookup_error != ESRCH &&
            lookup_error != EBADF && lookup_error != EPERM)
            error = lookup_error;
    } else {
        pw->pw_uid = entry->pw_uid;
        pw->pw_gid = entry->pw_gid;

        if (copy_string(&pw->pw_name, entry->pw_name, &next, end) &&
            copy_string(&pw->pw_passwd, entry->pw_passwd, &next, end) &&
            copy_string(&pw->pw_gecos, entry->pw_gecos, &next, end) &&
            copy_string(&pw->pw_dir, entry->pw_dir, &next, end) &&
            copy_string(&pw->pw_shell, entry->pw_shell, &next, end))
            *result = pw;
        else
            error = ERANGE;
    }

    ReleaseSemaphore(__clib4->usergroup_lock);

    return error;
}

int
getpwnam_r(const char *name, struct passwd *pw, char *buffer, size_t bufsize, struct passwd **result) {
    int error;

    ENTER();

    SHOWSTRING(name);

    if (name == NULL) {
        if (result != NULL)
            *result = NULL;
        error = EINVAL;
    } else {
        error = __getpw_r(name, 0, pw, buffer, bufsize, result);
    }

    /* POSIX asks only for the result, but callers such as wordexp() test
       errno for ERANGE to retry with a larger buffer. */
    if (error != 0)
        __set_errno(error);

    __check_abort();

    RETURN(error);
    return error;
}
