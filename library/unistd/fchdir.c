/*
 * $Id: unistd_fchdir.c,v 1.0 2021-02-14 18:31:00 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

int
fchdir(int file_descriptor) {
    int result = ERROR;
    struct _clib4 *__clib4 = __CLIB4;
    struct fd *fd;
    BPTR dir_lock = BZERO;
    int error = 0;

    ENTER();

    __check_abort_f(__clib4);

    /* The descriptor's flags and lock are read, and the lock duplicated,
       under the stdio and descriptor locks, as fstat() does, so a close()
       in another thread cannot unlock it in between. */
    __stdio_lock(__clib4);

    fd = __get_file_descriptor(__clib4, file_descriptor);
    if (fd == NULL) {
        __stdio_unlock(__clib4);
        __set_errno_r(__clib4, EBADF);
        goto out;
    }

    __fd_lock(fd);

    /* A descriptor open() made for a directory holds a lock on it */
    if (FLAG_IS_CLEAR(fd->fd_Flags, FDF_IS_DIRECTORY) || fd->fd_File == BZERO) {
        error = ENOTDIR;
    } else {
        dir_lock = DupLock(fd->fd_File);
        if (dir_lock == BZERO)
            error = __translate_io_error_to_errno(IoErr());
    }

    __fd_unlock(fd);
    __stdio_unlock(__clib4);

    if (dir_lock == BZERO) {
        __set_errno_r(__clib4, error);
        goto out;
    }

    /* As chdir() does */
    if (__clib4->__current_directory_changed) {
        BPTR old_dir = SetCurrentDir(dir_lock);

        if (__clib4->__unlock_current_directory && old_dir != BZERO)
            UnLock(old_dir);
    } else {
        __clib4->__original_current_directory = SetCurrentDir(dir_lock);
        __clib4->__current_directory_changed = TRUE;
    }
    __clib4->__unlock_current_directory = TRUE;

    /* No name is known: getcwd() asks for the directory's */
    __set_current_path("");

    result = OK;

out:

    RETURN(result);
    return (result);
}
