/*
 * $Id: uio_writev.c,v 1.6 2023-07-04 12:04:27 clib4devs Exp $
*/

#ifndef _UIO_HEADERS_H
#include "uio_headers.h"
#endif /* _UIO_HEADERS_H */

#ifndef _FCNTL_HEADERS_H
#include "fcntl/fcntl_headers.h"
#endif /* _FCNTL_HEADERS_H */

/*
 * No lock is held here: the write may wait for ever, and whoever needs the lock,
 * such as exit(), would wait with it.
 */
ssize_t
writev(int file_descriptor, const struct iovec *iov, int vec_count) {
    ssize_t result = EOF;
    ssize_t written;
    size_t total = 0;
    char *buffer;
    int first = 0;
    int error;
    int i;
    struct _clib4 *__clib4 = __CLIB4;

    ENTER();

    SHOWVALUE(file_descriptor);
    SHOWPOINTER(iov);
    SHOWVALUE(vec_count);

    error = __check_iovec(iov, vec_count);
    if (error != 0) {
        __set_errno_r(__clib4, error);
        goto out;
    }

    if (__get_file_descriptor(__clib4, file_descriptor) == NULL) {
        __set_errno_r(__clib4, EBADF);
        goto out;
    }

    /* The first vector with data */
    while (first < vec_count - 1 && iov[first].iov_len == 0)
        first++;

    for (i = first; i < vec_count; i++)
        total += iov[i].iov_len;

    /* A write can be short (a blocking pipe write cut by a signal): the count is
       what was written. A console with output processing may count more than it
       was given; that is all of it. */

    /* No other one: no copy is needed. Also for a size of 0, which only checks
     * the descriptor. */
    if (total == iov[first].iov_len) {
        written = __write_r(__clib4, file_descriptor, total > 0 ? iov[first].iov_base : &total, total);
        result = (written < (ssize_t) total) ? written : (ssize_t) total;
        goto out;
    }

    buffer = __malloc_r(__clib4, total);
    if (buffer != NULL) {
        char *b = buffer;

        for (i = first; i < vec_count; i++) {
            if (iov[i].iov_len > 0)
                memcpy(b, iov[i].iov_base, iov[i].iov_len);
            b += iov[i].iov_len;
        }

        written = __write_r(__clib4, file_descriptor, buffer, total);
        result = (written < (ssize_t) total) ? written : (ssize_t) total;

        __free_r(__clib4, buffer);
        goto out;
    }

    /* Too large for a copy: one vector after the other */
    result = 0;
    for (i = first; i < vec_count; i++) {
        if (iov[i].iov_len == 0)
            continue;

        written = __write_r(__clib4, file_descriptor, iov[i].iov_base, iov[i].iov_len);
        if (written < 0) {
            /* POSIX: after part of the data, the count written */
            if (result == 0)
                result = EOF;
            break;
        }

        /* A short write ends the call: the following buffers must not be
           written after a gap. */
        if ((size_t) written < iov[i].iov_len) {
            result += written;
            break;
        }

        result += iov[i].iov_len;
    }

out:

    RETURN(result);
    return (result);
}
