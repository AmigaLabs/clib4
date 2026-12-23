/*
 * $Id: usergroup_getpwuid_r.c,v 1.0 2023-04-13 12:04:27 clib4devs Exp $
*/

#ifndef _USERGROUP_HEADERS_H
#include "usergroup_headers.h"
#endif /* _USERGROUP_HEADERS_H */

/* See __getpw_r() in getpwnam_r.c. */
int
getpwuid_r(uid_t uid, struct passwd *pw, char *buffer, size_t bufsize, struct passwd **result) {
    int error;

    ENTER();

    SHOWVALUE(uid);

    error = __getpw_r(NULL, uid, pw, buffer, bufsize, result);

    /* POSIX asks only for the result, but callers such as wordexp() test
       errno for ERANGE to retry with a larger buffer. */
    if (error != 0)
        __set_errno(error);

    __check_abort();

    RETURN(error);
    return error;
}
