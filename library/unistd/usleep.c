/*
 * $Id: unistd_usleep.c,v 1.3 2006-01-08 12:04:27 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

int
usleep(unsigned long microseconds) {
    int result;
	struct _clib4 *__clib4 = __CLIB4;
    ENTER();

    SHOWVALUE(microseconds);

    struct timeval tv;
    tv.tv_sec = 0;
    tv.tv_usec = microseconds;

    uint32_t caught = __clib4->__signals_caught;
    BOOL by_break;
    result = __time_delay(TR_ADDREQUEST, &tv, NULL, &by_break); // EINTR can be returned inside the call

    /* A ^C that ended the delay runs its SIGINT handler here: if a handler
       ran, the sleep was interrupted by a signal */
    __check_abort_f(__clib4);
    if (result == OK && by_break && __clib4->__signals_caught != caught) {
        result = EINTR;
    }

	if (result != OK) {
		__set_errno_r(__clib4, result);
		result = -1;
	}

    RETURN(result);
    return result;
}
