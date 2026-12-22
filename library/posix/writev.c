/*
 * $Id: uio_writev.c,v 1.6 2023-07-04 12:04:27 clib4devs Exp $
*/

#ifndef _UIO_HEADERS_H
#include "uio_headers.h"
#endif /* _UIO_HEADERS_H */

ssize_t
writev(int file_descriptor, const struct iovec *iov, int vec_count) {
    ssize_t result = EOF;
    struct file_action_message msg;
    ssize_t total_num_bytes_written;
    int64_t written;
    char *buffer = NULL;
    struct fd *fd = NULL;
    int i;
    struct _clib4 *__clib4 = __CLIB4;

    ENTER();

    SHOWVALUE(file_descriptor);
    SHOWPOINTER(iov);
    SHOWVALUE(vec_count);

    __stdio_lock(__clib4);

    if (iov == NULL) {
        __set_errno_r(__clib4, EFAULT);
        goto out;
    }

    if (vec_count < 1 || vec_count > MAX_IOVEC) {
        __set_errno_r(__clib4, EINVAL);
        goto out;
    }

    /* Check for overflow. An expensive test, but better to do it
       here than in the write loop. */
    for (i = 0, total_num_bytes_written = 0; i < vec_count; i++) {
        if (iov[i].iov_len > (size_t)(SSIZE_MAX - total_num_bytes_written)) /* Overflow. */
        {
            __set_errno_r(__clib4, EINVAL);
            goto out;
        }
        total_num_bytes_written += iov[i].iov_len;
    }

    fd = __get_file_descriptor(__clib4, file_descriptor);
    if (fd == NULL) {
        __set_errno_r(__clib4, EBADF);
        goto out;
    }

    __fd_lock(fd);

    buffer = __malloc_r(__clib4, total_num_bytes_written);
    if (buffer != NULL) {
        char *b = buffer;

        for (i = 0; i < vec_count; i++) {
            memcpy(b, iov[i].iov_base, iov[i].iov_len);
            b += iov[i].iov_len;
        }

        msg.fam_Action = file_action_write;
        msg.fam_Data = buffer;
        msg.fam_Size = total_num_bytes_written;

        written = (*fd->fd_Action)(__clib4, fd, &msg);
        if (written == EOF) {
            __set_errno_r(__clib4, msg.fam_Error);
            goto out;
        }

        /* A write can be short (a blocking pipe write cut by a signal): the
           count is what was written. A console with output processing may
           count more than it was given; that is all of it. */
        result = (written < total_num_bytes_written) ? (ssize_t) written : total_num_bytes_written;
    } else {
        ssize_t done = 0;

        for (i = 0; i < vec_count; i++) {

            if (iov[i].iov_len > 0) {
                msg.fam_Action = file_action_write;
                msg.fam_Data = (char *) iov[i].iov_base;
                msg.fam_Size = iov[i].iov_len;

                written = (*fd->fd_Action)(__clib4, fd, &msg);
                if (written == EOF) {
                    /* POSIX: after part of the data, the count written */
                    if (done > 0) {
                        result = done;
                        goto out;
                    }
                    __set_errno_r(__clib4, msg.fam_Error);
                    goto out;
                }

                /* A short write ends the call: the following buffers must
                   not be written after a gap. */
                if (written < (int64_t) iov[i].iov_len) {
                    done += (ssize_t) written;
                    break;
                }
                done += iov[i].iov_len;
            }
        }

        result = done;
    }

out:

    if (buffer != NULL)
        __free_r(__clib4, buffer);

    __fd_unlock(fd);
    __stdio_unlock(__clib4);

    RETURN(result);
    return (result);
}
