/*
 * $Id: time_clock_gettime64.c,v 1.0 2023-03-03 16:55:42 clib4devs Exp $
*/

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

#ifndef _TIMEZONE_HEADERS_H
#include "timezone_headers.h"
#endif /* _TIMEZONE_HEADERS_H */

int
clock_gettime64(clockid_t clk_id, struct timespec64 *t) {
    struct _clib4 *__clib4 = __CLIB4;

    switch (clk_id) {
        case CLOCK_REALTIME:
        case CLOCK_MONOTONIC:
        case CLOCK_MONOTONIC_RAW:
            break;
        case CLOCK_PROCESS_CPUTIME_ID:
        case CLOCK_THREAD_CPUTIME_ID: {
            /* The CPU time of the program, or of the calling thread */
            struct timespec cpu;

            __cpu_time(__clib4, clk_id == CLOCK_THREAD_CPUTIME_ID, &cpu);
            t->tv_sec = cpu.tv_sec;
            t->tv_nsec = cpu.tv_nsec;
            return 0;
        }
        default:
            __set_errno(EINVAL);
            return -1;
    }

	/* Our clock is alwayy present for reading */

    DECLARE_TIMERBASE_R(__clib4);
    DECLARE_TIMEZONEBASE_R(__clib4);

    /* timer.device's seconds are unsigned 32 bit (since 1978 for the system
       time), so they reach past 2038 */
    struct TimeVal tv;
    int64_t seconds;
    int32 gmtoffset = 0;
    int8 dstime = -1;

    //Set default value for tv
    tv.Seconds = tv.Microseconds = 0;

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
            GetUpTime(&tv);
        }
        seconds = (int64_t) tv.Seconds;
    } else {
        /*
        A settable system-wide clock that measures real (i.e., wall-clock) time.
        */
        if (ITimezone) {
            GetTimezoneAttrs(NULL, TZA_UTCOffset, &gmtoffset, TZA_TimeFlag, &dstime, TAG_DONE);
        }

        if (ITimer) {
            GetSysTime(&tv);
        }

        /* 2922 is the number of days between 1.1.1970 and 1.1.1978 */
        seconds = (int64_t) tv.Seconds + (2922 * 24 * 60 + (int64_t) gmtoffset) * 60;
    }

    /* GetSysTime may occasionally return Microseconds >= 1000000 during
     * timer rollover: carry it into the seconds. */
    t->tv_sec = seconds + tv.Microseconds / 1000000;
    t->tv_nsec = (long) (tv.Microseconds % 1000000) * 1000;

    RETURN(0);
    return 0;
}
