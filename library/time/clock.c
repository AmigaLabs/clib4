/*
 * $Id: time_clock.c,v 1.8 2022-07-18 12:04:27 clib4devs Exp $
*/

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#ifndef _STDLIB_CONSTRUCTOR_H
#include "stdlib_constructor.h"
#endif /* _STDLIB_CONSTRUCTOR_H */

void clock_init(void) {
    ENTER();
    struct _clib4 *__clib4 = __CLIB4;

    /* Remember when this program was started. */
    SHOWMSG("Calling gettimeofday");
    gettimeofday(&__clib4->clock, NULL);
    /* Generate random seed */
    __clib4->__random_seed = time(NULL);

    LEAVE();

    CONSTRUCTOR_SUCCEED();
}

clock_t
clock(void) {
    struct timespec cpu;

    /* The CPU time of the program, all its threads */
    __cpu_time(__CLIB4, FALSE, &cpu);

    return (clock_t) ((uint64) cpu.tv_sec * CLOCKS_PER_SEC + cpu.tv_nsec / (1000000000 / CLOCKS_PER_SEC));
}
