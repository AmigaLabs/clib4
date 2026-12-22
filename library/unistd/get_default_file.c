/*
 * $Id: fcntl_get_default_file.c,v 1.8 2006-11-16 14:39:23 clib4devs Exp $
*/

#ifndef _FCNTL_HEADERS_H
#include "../fcntl/fcntl_headers.h"
#endif /* _FCNTL_HEADERS_H */

/* See <unistd.h>. A descriptor that is not open is an error the caller can
   test for, so it fails with EBADF rather than tripping an assertion. */
int
__get_default_file(int file_descriptor, long *file_ptr) {
    int result = ERROR;
    struct fd *fd = NULL;
    struct _clib4 *__clib4 = __CLIB4;

    if (file_ptr == NULL) {
        __set_errno_r(__clib4, EFAULT);
        goto out;
    }

    fd = __get_file_descriptor(__clib4, file_descriptor);
    if (fd == NULL) {
        __set_errno_r(__clib4, EBADF);
        goto out;
    }

    __fd_lock(fd);

    (*file_ptr) = (long) __resolve_fd_file(fd);

    result = OK;

out:

    __fd_unlock(fd);

    return (result);
}
