/*
 * $Id: times_times.c,v 1.0 2021-02-07 12:42:45 clib4devs Exp $
*/

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

clock_t
times(struct tms *tp)
{
    struct _clib4 *__clib4 = __CLIB4;
    struct timespec cpu;
    struct timeval up;

    DECLARE_TIMERBASE_R(__clib4);

    /* The CPU time of the program. AmigaOS does not tell user from system
       time, and keeps none for programs this one started. */
    __cpu_time(__clib4, FALSE, &cpu);
    tp->tms_utime = (clock_t) ((uint64) cpu.tv_sec * CLK_TCK + cpu.tv_nsec / (1000000000 / CLK_TCK));
    tp->tms_stime = 0;
    tp->tms_cutime = 0;
    tp->tms_cstime = 0;

    /* The elapsed real time from a point in the past (the system start), in
       clock ticks. It wraps around in a 32-bit clock_t: only differences of
       two calls are meaningful. */
    GetUpTime((struct TimeVal *) &up);

    return (clock_t) ((uint64) up.tv_sec * CLK_TCK + (uint64) up.tv_usec * CLK_TCK / 1000000);
}