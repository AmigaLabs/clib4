/*
 * $Id: time_clock_gettime.c,v 2.0 2023-05-26 16:55:42 clib4devs Exp $
*/

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

#ifndef _TIMEZONE_HEADERS_H
#include "timezone_headers.h"
#endif /* _TIMEZONE_HEADERS_H */

int
clock_gettime(clockid_t clk_id, struct timespec *t) {

    struct _clib4 *__clib4 = __CLIB4;

    switch (clk_id) {
        case CLOCK_REALTIME:
        case CLOCK_MONOTONIC:
        case CLOCK_MONOTONIC_RAW:
            break;
        case CLOCK_PROCESS_CPUTIME_ID:
        case CLOCK_THREAD_CPUTIME_ID:
            /* The CPU time of the program, or of the calling thread */
            __cpu_time(__clib4, clk_id == CLOCK_THREAD_CPUTIME_ID, t);
            return 0;
        default:
            __set_errno_r(__clib4, EINVAL);
            return -1;
    }

	/* Our clock is always present for reading */

    DECLARE_TIMERBASE_R(__clib4);
    DECLARE_TIMEZONEBASE_R(__clib4);

    struct timeval tv;
    int32 gmtoffset = 0;
    int8 dstime = -1;

    //Set default value for tv
    tv.tv_sec = tv.tv_usec = 0;

    if (clk_id == CLOCK_MONOTONIC || clk_id == CLOCK_MONOTONIC_RAW) {
        /*
        CLOCK_MONOTONIC
            A nonsettable system-wide clock that represents monotonic
            time since—as described by POSIX—"some unspecified point
            in the past". On clib4, that point corresponds to the
            number of seconds that the system has been running since
            it was booted.

        CLOCK_MONOTONIC_RAW
              Similar  to  CLOCK_MONOTONIC, but provides access to a raw hard‐
              ware-based time that is not subject to NTP adjustments.
        */

        if (ITimer) {
            GetUpTime((struct TimeVal *) &tv);
        }
    } else {
        /*
        A settable system-wide clock that measures real (i.e., wall-clock) time.
        */
        if (ITimezone) {
            GetTimezoneAttrs(NULL, TZA_UTCOffset, &gmtoffset, TZA_TimeFlag, &dstime, TAG_DONE);
        }

        if (ITimer) {
            GetSysTime((struct TimeVal *) &tv);
        }

        /* 2922 is the number of days between 1.1.1970 and 1.1.1978 */
        tv.tv_sec += (2922 * 24 * 60 + gmtoffset) * 60;
    }
    t->tv_sec = tv.tv_sec;
    t->tv_nsec = tv.tv_usec * 1000;

    /* Normalize: ensure tv_nsec is in [0, 999999999] range.
     * GetSysTime may occasionally return Microseconds >= 1000000
     * during timer rollover, causing tv_nsec to be out of range or
     * even negative (signed overflow from usec * 1000). */
    if (t->tv_nsec >= 1000000000L) {
        t->tv_sec += t->tv_nsec / 1000000000L;
        t->tv_nsec = t->tv_nsec % 1000000000L;
    }
    if (t->tv_nsec < 0) {
        t->tv_sec--;
        t->tv_nsec += 1000000000L;
    }

    return 0;
}
