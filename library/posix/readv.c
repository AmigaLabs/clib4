/*
 * $Id: uio_readv.c,v 1.6 2006-01-08 12:04:27 clib4devs Exp $
*/

#ifndef _UIO_HEADERS_H
#include "uio_headers.h"
#endif /* _UIO_HEADERS_H */

#ifndef _FCNTL_HEADERS_H
#include "fcntl/fcntl_headers.h"
#endif /* _FCNTL_HEADERS_H */

/* The most that is asked of a socket, a pipe, a console or a serial line at once. No datagram
 * is larger. */
#define STREAM_READ_MAX 65536

/*
 * The data comes from one read(), as POSIX has it: readv() waits only until
 * there is any, and returns what there is. A read() for each vector would wait
 * again when the data ends where a vector does.
 *
 * No lock is held here: the read may wait for ever, and whoever needs the lock,
 * such as exit(), would wait with it.
 */
ssize_t
readv(int file_descriptor, const struct iovec *iov, int vec_count) {
    ssize_t result = EOF;
    ssize_t num_bytes_read;
    size_t total = 0;
    size_t left;
    char *buffer;
    struct fd *fd;
    BOOL is_stream;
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

    fd = __get_file_descriptor(__clib4, file_descriptor);
    if (fd == NULL) {
        __set_errno_r(__clib4, EBADF);
        goto out;
    }

    is_stream = (fd->fd_Flags & (FDF_IS_SOCKET | FDF_PIPE | FDF_IS_INTERACTIVE | FDF_IS_SERIAL)) != 0;

    /* The first vector that takes data */
    while (first < vec_count - 1 && iov[first].iov_len == 0)
        first++;

    for (i = first; i < vec_count; i++)
        total += iov[i].iov_len;

    /* No other one: no copy is needed. Also for a size of 0, which only checks
     * the descriptor. */
    if (total == iov[first].iov_len) {
        result = __read_internal(__clib4, file_descriptor, total > 0 ? iov[first].iov_base : &total, total);
        goto out;
    }

    if (is_stream && total > STREAM_READ_MAX)
        total = STREAM_READ_MAX;

    buffer = __malloc_r(__clib4, total);
    if (buffer != NULL) {
        result = __read_internal(__clib4, file_descriptor, buffer, total);

        for (i = first, left = result > 0 ? (size_t) result : 0; left > 0; i++) {
            size_t len = iov[i].iov_len < left ? iov[i].iov_len : left;

            if (len > 0)
                memcpy(iov[i].iov_base, buffer + (result - left), len);
            left -= len;
        }

        __free_r(__clib4, buffer);
        goto out;
    }

    /* Too large for a copy: one vector after the other, but only the first where
     * the next read could wait. */
    result = 0;
    for (i = first; i < vec_count; i++) {
        if (iov[i].iov_len == 0)
            continue;

        num_bytes_read = __read_internal(__clib4, file_descriptor, iov[i].iov_base, iov[i].iov_len);
        if (num_bytes_read < 0) {
            /* After part of the data, the count read */
            if (result == 0)
                result = EOF;
            break;
        }

        result += num_bytes_read;
        if (is_stream || (size_t) num_bytes_read < iov[i].iov_len)
            break;
    }

out:

    RETURN(result);
    return (result);
}
