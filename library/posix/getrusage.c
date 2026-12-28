/*
 * $Id: resource_getrusage.c,v 1.0 2021-01-19 16:35:27 clib4devs Exp $
*/

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

#ifndef _LOCALE_HEADERS_H
#include "locale_headers.h"
#endif /* _LOCALE_HEADERS_H */

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#include <sys/resource.h>

int
getrusage(int who, struct rusage *rusage) {
    ENTER();
    struct _clib4 *__clib4 = __CLIB4;

    if (__clib4 == NULL) {
        RETURN(-1);
        return -1;
    }

    if (rusage == NULL) {
        __set_errno_r(__clib4, EINVAL);
        RETURN(-1);
        return -1;
    }

    SHOWVALUE(who);
    SHOWPOINTER(rusage);

    int status = 0;

    switch (who) {
        case RUSAGE_SELF: {
                struct timespec cpu;

                /* The CPU time of the program, all its threads. AmigaOS does
                   not tell user from system time: it is all user time. */
                __cpu_time(__clib4, FALSE, &cpu);

                memcpy(rusage, &__clib4->ru, sizeof(struct rusage));
                rusage->ru_utime.tv_sec = cpu.tv_sec;
                rusage->ru_utime.tv_usec = cpu.tv_nsec / 1000;
                rusage->ru_stime.tv_sec = 0;
                rusage->ru_stime.tv_usec = 0;
            }
            break;

        case RUSAGE_CHILDREN:
            memcpy(rusage, &__clib4->ru, sizeof(struct rusage));
            break;

        default:
            __set_errno_r(__clib4, EINVAL);
            status = -1;
            break;
    }

    RETURN(status);
    return status;
}