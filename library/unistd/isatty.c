/*
 * $Id: unistd_isatty.c,v 1.12 2024-03-30 13:12:59 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

/* 1 for a descriptor open on a terminal: a console, a serial device or
 * another interactive handle. Otherwise 0 with errno set, as callers rely
 * on (a test of isatty() is often followed by a report of errno):
 * EBADF for a descriptor that is not open, ENOTTY for any other. */
int
isatty(int file_descriptor) {
    int result = 0;
    int error = ENOTTY;
    struct fd *fd;
    struct _clib4 *__clib4 = __CLIB4;

    ENTER();

    SHOWVALUE(file_descriptor);

    __check_abort_f(__clib4);

    __stdio_lock(__clib4);

    fd = __get_file_descriptor(__clib4, file_descriptor);
    if (fd == NULL) {
        error = EBADF;
        goto out;
    }

    __fd_lock(fd);

    /* A socket and a pipe are no terminal, and a directory descriptor
       holds a lock, not a file handle that IsInteractive() could test. */
    if (FLAG_IS_SET(fd->fd_Flags, FDF_IS_SOCKET) ||
        FLAG_IS_SET(fd->fd_Flags, FDF_PIPE) ||
        FLAG_IS_SET(fd->fd_Flags, FDF_IS_DIRECTORY)) {
        __fd_unlock(fd);
        goto out;
    }

    if (FLAG_IS_SET(fd->fd_Flags, FDF_IS_INTERACTIVE) || FLAG_IS_SET(fd->fd_Flags, FDF_IS_SERIAL)) {
        result = 1;
    } else {
        BPTR file = __resolve_fd_file(fd);

        if (file != BZERO && IsInteractive(file))
            result = 1;
    }

    __fd_unlock(fd);

out:

    __stdio_unlock(__clib4);

    if (result == 0)
        __set_errno(error);

    RETURN(result);
    return (result);
}
