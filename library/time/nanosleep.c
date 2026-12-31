/*
 * $Id: unistd_usleep.c,v 1.4 2021-02-02 18:49:27 clib4devs Exp $
*/

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#ifndef PROTO_TIMER_H
#include <proto/timer.h>
#endif /* PROTO_TIMER_H */

int
nanosleep(const struct timespec *req, struct timespec *rem) {
    struct timeval tv;
	struct _clib4 *__clib4 = __CLIB4;
    DECLARE_TIMERBASE_R(__clib4);
    struct TimeVal t0 = {0, 0}, t1 = {0, 0};

    ENTER();
	if (req == NULL) {
		__set_errno_r(__clib4, EFAULT);
		RETURN(-1);
		return -1;
	}

	if (req->tv_sec < 0 || req->tv_nsec < 0 || req->tv_nsec >= 1000000000) {
		__set_errno_r(__clib4, EINVAL);
		RETURN(-1);
		return -1;
	}

    TIMESPEC_TO_TIMEVAL(&tv, req);

    if (rem != NULL && ITimer != NULL)
        GetUpTime(&t0);

    uint32_t caught = __clib4->__signals_caught;
    BOOL by_break;
    int result = __time_delay(TR_ADDREQUEST, &tv, NULL, &by_break); // EINTR can be returned inside the call

    /* A ^C that ended the delay runs its SIGINT handler here: if a handler
       ran, the sleep was interrupted by a signal */
    __check_abort_f(__clib4);
    if (result == OK && by_break && __clib4->__signals_caught != caught) {
        result = EINTR;
    }

    /* Interrupted (a signal handler ran, as after a kill()): POSIX has the
       time that was left in rem */
    if (result == EINTR && rem != NULL) {
        uint64 want = (uint64) req->tv_sec * 1000000000ULL + (uint64) req->tv_nsec;
        uint64 slept = 0;

        if (ITimer != NULL) {
            GetUpTime(&t1);
            slept = (((uint64) t1.Seconds * 1000000 + t1.Microseconds) -
                     ((uint64) t0.Seconds * 1000000 + t0.Microseconds)) * 1000ULL;
        }
        want = (slept < want) ? want - slept : 0;
        rem->tv_sec = (time_t) (want / 1000000000ULL);
        rem->tv_nsec = (long) (want % 1000000000ULL);
    }
	/* nanosleep result is expecting -1 on error with errno() set */
	if (result != OK) {
		__set_errno_r(__clib4, result);
		result = -1;
	}

    RETURN(result);
    return result;
}
