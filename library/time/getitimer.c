/*
 * $Id: time_getitimer.c,v 1.0 2022-03-14 18:06:24 clib4devs Exp $
 */

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

int
getitimer(int which, struct itimerval *curr_value) {
    struct _clib4 *__clib4 = __CLIB4;

    if (which < ITIMER_REAL || which > ITIMER_PROF) {
        __set_errno_r(__clib4, EINVAL);
        return -1;
    }

    if (curr_value == NULL) {
        __set_errno_r(__clib4, EFAULT);
        return -1;
    }

    switch (which) {
        case ITIMER_REAL: {
            struct TimerNode *node;
            BOOL on_timer;

            /* The time left, not the time gone; 0 0 when disarmed */
            memset(curr_value, 0, sizeof(*curr_value));
            ObtainSemaphore(__clib4->__itimer_semaphore);
            node = __itimer_find(__clib4, &on_timer);
            if (node != NULL && node->tn_Port != NULL)
                __itimer_get(__clib4, node, curr_value);
            ReleaseSemaphore(__clib4->__itimer_semaphore);
        }
            break;
        case ITIMER_VIRTUAL:
            __set_errno_r(__clib4, ENOSYS);
            return -1;
            break;
        case ITIMER_PROF:
            __set_errno_r(__clib4, ENOSYS);
            return -1;
            break;
        default:
            break;
    }
    return 0;
}