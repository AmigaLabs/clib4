/*
 * $Id: stdio_flockfile.c,v 1.7 2025-06-28 12:04:24 clib4devs Exp $
*/

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

void
flockfile(FILE *stream) {
    struct _clib4 *__clib4 = __CLIB4;

    /* While the exit ends the threads: a wait that it can end.
       AttemptSemaphoreWithSignal() came with exec V53.77. */
    if (stream != NULL && __thread_wait_f(__clib4, THREAD_LEFT) &&
        (SysBase->lib_Version > 53 || (SysBase->lib_Version == 53 && SysBase->lib_Revision >= 77))) {
        struct iob *file = (struct iob *) stream;
        struct SignalSemaphore *lock = file->iob_Lock;
        ULONG sigs = 0, owed = 0;

        if (FLAG_IS_SET(file->iob_Flags, IOBF_IN_USE) && lock != NULL) {
            __thread_wait_f(__clib4, THREAD_WAITS);
            do {
                sigs = AttemptSemaphoreWithSignal(lock, SIGBREAKF_CTRL_C);
                if (sigs != 0) {
                    /* The exit's, unless the thread goes on */
                    if (__thread_wait_f(__clib4, THREAD_WAITED))
                        __thread_wait_f(__clib4, THREAD_ENDS);
                    owed |= sigs;
                    SetSignal(0, sigs);
                    __thread_wait_f(__clib4, THREAD_WAITS);
                }
            } while (sigs != 0);
            __thread_waited_f(__clib4);
            /* As __flockfile_r() does; the stream may have been closed meanwhile */
            SET_FLAG(file->iob_Flags, IOBF_LOCKED);
            file->iob_TaskLock = (struct Task *) __clib4->self;
            if (owed != 0)
                Signal(FindTask(NULL), owed);
            return;
        }
    }
    __flockfile_r(__clib4, stream);
}

void
__flockfile_r(struct _clib4 *__clib4, FILE *stream) {
    struct iob *file = (struct iob *) stream;

    if (stream == NULL) {
        SHOWMSG("invalid stream parameter");
        __set_errno_r(__clib4, EFAULT);
        goto out;
    }

    assert(FLAG_IS_SET(file->iob_Flags, IOBF_IN_USE));

    if (FLAG_IS_CLEAR(file->iob_Flags, IOBF_IN_USE)) {
        SHOWMSG("this file is not even in use");
        __set_errno_r(__clib4, EBADF);
        goto out;
    }

    if (file->iob_Lock != NULL) {
        ObtainSemaphore(file->iob_Lock);
        SET_FLAG(file->iob_Flags, IOBF_LOCKED);
        file->iob_TaskLock = (struct Task *) __clib4->self;
    }
out:
    return;
}