/*
 * $Id: time_clock_nanosleep.c,v 1.0 2021-03-01 17:55:42 clib4devs Exp $
*/

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

/*
 * POSIX: clock_nanosleep() returns 0 or the error number; errno is left as
 * it was. The sleeps go through nanosleep(), which reports its errors in
 * errno, so errno is saved before and put back afterwards.
 */
int
clock_nanosleep(clockid_t clock_id, int flags, const struct timespec *request, struct timespec *remain) {
    int saved_errno;
    int result = 0;

    ENTER();

    // Validate timespec
    if (request == NULL || request->tv_nsec < 0 || (unsigned long)request->tv_nsec >= NSEC_PER_SEC) {
        RETURN(EINVAL);
        return EINVAL;
    }

    // Validate clock
    switch (clock_id) {
        case CLOCK_MONOTONIC:
        case CLOCK_REALTIME:
            break;
        default:
            RETURN(EINVAL);
            return EINVAL;
    }

    if (flags != 0 && flags != TIMER_ABSTIME) {
        RETURN(EINVAL);
        return EINVAL;
    }

    saved_errno = __get_errno();

    if (flags == TIMER_ABSTIME) {
        struct timespec ts_rel;
        struct timespec ts_now;

        for (;;) {
            // Get current time with requested clock
            if (clock_gettime(clock_id, &ts_now) != 0) {
                result = __get_errno();
                break;
            }

            // Calculate relative timespec
            ts_rel.tv_sec  = request->tv_sec  - ts_now.tv_sec;
            ts_rel.tv_nsec = request->tv_nsec - ts_now.tv_nsec;
            if (ts_rel.tv_nsec < 0) {
                ts_rel.tv_sec  -= 1;
                ts_rel.tv_nsec += NSEC_PER_SEC;
            }

            // The time has been reached (or was already past at the call)
            if (ts_rel.tv_sec < 0 || (ts_rel.tv_sec == 0 && ts_rel.tv_nsec == 0))
                break;

            // "The absolute clock_nanosleep() function has no effect on the
            // structure referenced by remain", so do not pass remain here.
            // The sleep can end a little early, so the clock is read again.
            if (nanosleep(&ts_rel, NULL) != 0) {
                result = __get_errno();
                break;
            }
        }
    } else {
        if (nanosleep(request, remain) != 0)
            result = __get_errno();
    }

    __set_errno(saved_errno);

    RETURN(result);
    return result;
}
