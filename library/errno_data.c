/*
 * $Id: errno_data.c,v 1.4 2023-04-27 12:04:22 clib4devs Exp $
*/

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

int *
__errno_r(struct _clib4 *__clib4) {
    /* Each thread has its own errno; the main process keeps _errno */
    if (__clib4->__thread_errno_hook != NULL && (struct Task *) __clib4->self != FindTask(NULL)) {
        int *own = __clib4->__thread_errno_hook();

        if (own != NULL)
            return own;
    }
    return &__clib4->_errno;
}

int *
__errno() {
    return __errno_r(__CLIB4);
}

/* bsdsocket.library writes errno into _errno for every task that uses the
 * program's socket base: after a failed socket call, a thread copies it to
 * its own errno. */
extern void __socket_errno_to_thread(void);

void
__socket_errno_to_thread(void) {
    struct _clib4 *__clib4 = __CLIB4;
    int *own;

    /* A stack with the error hook (Roadshow) has already set it, in the
     * calling task; the shared _errno may by now hold another task's. */
    if (__clib4->__thread_safe_errno_h_errno)
        return;

    own = __errno_r(__clib4);
    if (own != &__clib4->_errno)
        *own = __clib4->_errno;
}

int *
__h_errno() {
    return &__CLIB4->_h_errno;
}

int *
__h_errno_r(struct _clib4 *__clib4) {
    return &__clib4->_h_errno;
}