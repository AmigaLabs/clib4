/*
 * $Id: unistd_fpathconf.c,v 1.4 2024-07-04 16:36:48 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

/* Is the handle one end of a pipe? A name opened on PIPE: with open() is a
   pipe that carries no FDF_PIPE. The PIPE: handler cannot be told by its
   device name (DevNameFromFH() fails for its handles), but its examine
   data says it is a pipe, as fstat() reports it (S_IFIFO). */
static BOOL
is_pipe_handler(BPTR file) {
    struct ExamineData *exd;
    BOOL is_pipe = FALSE;

    exd = ExamineObjectTags(EX_FileHandleInput, file, TAG_DONE);
    if (exd != NULL) {
        is_pipe = (BOOL) EXD_IS_PIPE(exd);
        FreeDosObject(DOS_EXAMINEDATA, exd);
    }

    return is_pipe;
}

long
fpathconf(int file_descriptor, int name) {
    struct FileHandle *fh;
    BPTR default_file;
    int error = 0;
    long ret = -1;
    struct fd *fd;
    struct _clib4 *__clib4 = __CLIB4;

    ENTER();

    fd = __get_file_descriptor(__clib4, file_descriptor);
    if (fd == NULL) {
        error = EBADF;
        goto out;
    }

    if (FLAG_IS_SET(fd->fd_Flags, FDF_IS_SOCKET)) {
        error = EBADF;
        goto out;
    }

    /* A pipe is no file system, which __pathconf() asks for first, but
       _PC_PIPE_BUF is the one value POSIX defines for it: the size of a
       write that is never split, as __pathconf() gives for a file system. */
    if (FLAG_IS_SET(fd->fd_Flags, FDF_PIPE) && name == _PC_PIPE_BUF) {
        ret = 512;
        goto out;
    }

    error = __get_default_file(file_descriptor, &default_file);
    if (error != 0)
        goto out;

    if (name == _PC_PIPE_BUF && is_pipe_handler(default_file)) {
        ret = 512;
        goto out;
    }

    fh = BADDR(default_file);

    ret = __pathconf(fh->fh_MsgPort, name);

out:

    if (ret == -1 && error != 0)
        __set_errno(error);

    RETURN(ret);
    return (ret);
}
