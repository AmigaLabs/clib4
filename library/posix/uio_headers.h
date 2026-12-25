/*
 * $Id: uio_headers.h,v 1.2 2006-01-08 12:04:27 clib4devs Exp $
*/

#ifndef _UIO_HEADERS_H
#define _UIO_HEADERS_H

/****************************************************************************/

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

/****************************************************************************/

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

/****************************************************************************/

#ifndef	_SYS_UIO_H
#include <sys/uio.h>
#endif /* _SYS_UIO_H */

/****************************************************************************/

/* The checks readv() and writev() make, for preadv() and pwritev(), which act
 * on the file before they call them. 0, or the errno value. */
static inline int
__check_iovec(const struct iovec *iov, int vec_count) {
    size_t total = 0;
    int i;

    if (iov == NULL)
        return EFAULT;

    if (vec_count < 1 || vec_count > MAX_IOVEC)
        return EINVAL;

    for (i = 0; i < vec_count; i++) {
        if (iov[i].iov_len > (size_t) SSIZE_MAX - total)
            return EINVAL;
        total += iov[i].iov_len;
    }

    return 0;
}

#endif /* _UIO_HEADERS_H */
