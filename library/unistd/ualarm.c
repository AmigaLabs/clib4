/*
 * $Id: unistd_ualarm.c.c,v 1.0 2022-03-16 09:34:24 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

useconds_t
ualarm(useconds_t value, useconds_t interval) {
    /* setitimer() wants tv_usec below 1000000: ualarm(1500000, 0) is 1 s 500000 us */
    struct itimerval it = {
            .it_interval.tv_sec = interval / 1000000,
            .it_interval.tv_usec = interval % 1000000,
            .it_value.tv_sec = value / 1000000,
            .it_value.tv_usec = value % 1000000
    }, it_old = {0};

    if (setitimer(ITIMER_REAL, &it, &it_old) != 0)
        return (useconds_t) -1;
    return it_old.it_value.tv_sec * 1000000 + it_old.it_value.tv_usec;
}
