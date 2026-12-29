/*
 * $Id: unistd_pipe2.c,v 1.0 2020-01-14 12:35:27 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#include <time.h>

#include "spawn_utils.h"

int pipe2(int fd[2], int flags) {
    char pipe_name[1024] = {0};
    struct _clib4 *__clib4 = __CLIB4;

    /* Check the supported flags.  */
    if ((flags & ~(O_NONBLOCK|O_CLOEXEC)) != 0) {
        __set_errno(EINVAL);
        RETURN(-1);
        return -1;
    }

    ENTER();
    DECLARE_UTILITYBASE();

    ObtainSemaphore(__clib4->__pipe_semaphore);
#ifdef USE_TEMPFILES
    snprintf(pipe_name, sizeof(pipe_name), "T:%x.%08lx%08lx", __clib4->__pipenum++, (unsigned long) getpid(), (unsigned long) time(NULL));
    // Delete the file if exists (we don't need to check if file exists)
    Delete(pipe_name);
#else
    if (flags & O_NONBLOCK)
        snprintf(pipe_name, sizeof(pipe_name), "PIPE:%x.%lx.%lx/%d/1/NOBLOCK", __clib4->__pipenum++, (unsigned long) getpid(), (unsigned long) time(NULL), PIPE_CAPACITY);
    else
        snprintf(pipe_name, sizeof(pipe_name), "PIPE:%x.%lx.%lx/%d/1", __clib4->__pipenum++, (unsigned long) getpid(), (unsigned long) time(NULL), PIPE_CAPACITY);
#endif // USE_TEMPFILES
    ReleaseSemaphore(__clib4->__pipe_semaphore);

    fd[1] = open(pipe_name, O_WRONLY | O_CREAT, S_IRUSR | S_IWUSR);
    fd[0] = (fd[1] == -1) ? -1 : open(pipe_name, O_RDONLY);

    if (fd[0] == -1) {
        /* The error of the open() that failed, such as EMFILE */
        int error = __get_errno();

        if (fd[1] != -1)
            close(fd[1]);

        __set_errno(error);
        RETURN(-1);
        return -1;
    }

    /* Cross-reference each side so the write path can detect EPIPE */
    __change_fd_user_data(__clib4, fd[0], (void *)(uintptr_t)fd[1], NULL);
    __change_fd_user_data(__clib4, fd[1], (void *)(uintptr_t)fd[0], NULL);

    /* Mark FD as PIPE in case USE_TEMPFILES is used */
    struct fd *fd1 = __get_file_descriptor(__clib4, fd[0]);
    if (fd1 != NULL) {
        SET_FLAG(fd1->fd_Flags, FDF_PIPE);
    }

    struct fd *fd2 = __get_file_descriptor(__clib4, fd[1]);
    if (fd2 != NULL) {
        SET_FLAG(fd2->fd_Flags, FDF_PIPE);
    }
    if (flags & O_CLOEXEC) {
        SET_FLAG(fd1->fd_Flags, FDF_CLOEXEC);
        SET_FLAG(fd2->fd_Flags, FDF_CLOEXEC);
    }
    if (flags & O_NONBLOCK) {
        SET_FLAG(fd1->fd_Flags, FDF_NON_BLOCKING);
        SET_FLAG(fd2->fd_Flags, FDF_NON_BLOCKING);
    }

    /* One id for both ends: select()/poll() use it to find the writers */
    uint32 pipe_id = __new_pipe_id();
    if (fd1 != NULL)
        fd1->fd_PipeId = pipe_id;
    if (fd2 != NULL)
        fd2->fd_PipeId = pipe_id;
    RETURN(0);
    return 0;
}
