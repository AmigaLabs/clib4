/*
 * $Id: dirent_dirfd.c,v 1.1 2022-08-12 19:30:22 clib4devs Exp $
*/

#ifndef _DIRENT_HEADERS_H
#include "dirent_headers.h"
#endif /* _DIRENT_HEADERS_H */

int 
dirfd(DIR *dirp) {

    if (dirp == NULL) {
        __set_errno(EBADF);
        return -1;
    }

    /* Only a stream that fdopendir() made has a descriptor; opendir()
       reads the directory through a lock. Returning 0 here handed out
       standard input. POSIX lets dirfd() fail with ENOTSUP then. */
    if (((struct DirectoryHandle *) dirp)->dh_Fd <= 0) {
        __set_errno(ENOTSUP);
        return -1;
    }

    return ((struct DirectoryHandle *) dirp)->dh_Fd;
}