/*
 * $Id: unistd_getppid.c,v 1.5 2021-02-07 19:24:11 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

/* The parent of the program's main process, in every thread (see getpid()) */
pid_t
getppid(void) {
    pid_t result;

    ENTER();

    struct _clib4 *__clib4 = __CLIB4;
    struct Task *t = (__clib4 != NULL && __clib4->self != NULL) ? (struct Task *) __clib4->self : FindTask(NULL);

    if (t->tc_Node.ln_Type != NT_PROCESS) {
        result = 0;
    }
    else {
        result = ((struct Process *) t)->pr_ParentID;
    }

    RETURN(result);
    return (result);
}
