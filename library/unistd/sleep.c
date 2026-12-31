/*
 * $Id: unistd_sleep.c,v 1.6 2006-01-08 12:04:27 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#ifndef PROTO_TIMER_H
#include <proto/timer.h>
#endif /* PROTO_TIMER_H */

#include <signal.h>

unsigned int
sleep(unsigned int seconds) {
    ENTER();

    struct _clib4 *__clib4 = __CLIB4;
    DECLARE_TIMERBASE_R(__clib4);
    struct TimeVal t0 = {0, 0}, t1 = {0, 0};
    unsigned int result = 0;
    int error;
    BOOL by_alarm, by_break;
    uint32_t caught = __clib4->__signals_caught;

    SHOWVALUE(seconds);

    struct timeval tv;
    tv.tv_sec = seconds;
    tv.tv_usec = 0;

    if (ITimer != NULL)
        GetUpTime(&t0);

    error = __time_delay(TR_ADDREQUEST, &tv, &by_alarm, &by_break); // EINTR can be returned inside the call

    /* A SIGALRM without a handler ends the program by its default action,
     * as on Linux. */
    if (error == EINTR && by_alarm && __clib4->__signal_handler_table[SIGALRM - SIGHUP] == SIG_DFL)
        _exit(RETURN_ERROR);

    /* A ^C that ended the delay runs its SIGINT handler here */
    __check_abort_f(__clib4);
    if (error == 0 && by_break && __clib4->__signals_caught != caught) {
        error = EINTR;
    }

    if (error == EINTR) {
        /* Ended by a SIGALRM, a signal from kill() or a ^C, whose handler
         * has run: sleep() returns the seconds that were left, as POSIX
         * has it. */
        if (ITimer != NULL) {
            uint64 slept;

            GetUpTime(&t1);
            slept = ((uint64) t1.Seconds * 1000000 + t1.Microseconds) - ((uint64) t0.Seconds * 1000000 + t0.Microseconds);
            if (slept < (uint64) seconds * 1000000)
                /* Rounded to the nearest second, as glibc does */
                result = (unsigned int) (((uint64) seconds * 1000000 - slept + 500000) / 1000000);
        }
    }

    RETURN(result);
    return (result);
}
