/*
 * $Id: unistd_getpid.c,v 1.5 2021-02-07 19:24:11 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

/* The process id of the program: that of its main process. On AmigaOS a
 * pthread, and the task a SIGALRM handler can run on, is a process of its
 * own, but POSIX gives every thread of a process the same id. */
pid_t
getpid(void) {
    ENTER();

    struct _clib4 *__clib4 = __CLIB4;
    const struct Process *main_process = (__clib4 != NULL) ? __clib4->self : NULL;
    pid_t result = (pid_t) GetPID(main_process, GPID_PROCESS);

    RETURN(result);
    return (result);
}
