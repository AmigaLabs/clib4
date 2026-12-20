/*
 * $Id: unistd_pause.c,v 1.0 2022-03-15 08:39:45 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

int pause(void) {
	ENTER();
    struct _clib4 *__clib4 = __CLIB4;

	SetSignal(0, SIGBREAKF_CTRL_C | __clib4->_interrupting_alarm_signal | ( 1L << __clib4->__timer_port->mp_SigBit ) );
	uint32 signals = Wait(SIGBREAKF_CTRL_C | __clib4->_interrupting_alarm_signal | ( 1L << __clib4->__timer_port->mp_SigBit ));
	if (signals & SIGBREAKF_CTRL_C) {
		/* exit() on another thread, or in a SIGALRM handler (on the timer
		   process): leave with its value, not as a ^C break */
		if (__clib4->__exit_requested && (struct Task *) __clib4->self == FindTask(NULL)) {
			__clib4->__exit_requested = FALSE;
			_exit(__clib4->__exit_value);
		}
		SHOWMSG("Received SIGINT");
		raise(SIGINT);
	}
	/* Wait() has cleared _interrupting_alarm_signal: setting it again here would
	   end the next sleep() or usleep() at once */

	__set_errno_r(__clib4, EINTR);
	
	RETURN(-1);

    return -1;
}