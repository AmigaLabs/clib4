/*
 * $Id: unistd_pause.c,v 1.0 2022-03-15 08:39:45 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

int pause(void) {
	ENTER();
    struct _clib4 *__clib4 = __CLIB4;
	/* kill() from another program rings kill_wake: a signal that runs a
	   handler ends the wait, an ignored or blocked one does not */
	uint32 kill_wake = __kill_wake_mask(__clib4);
	uint32 wait_mask = SIGBREAKF_CTRL_C | __clib4->_interrupting_alarm_signal | ( 1L << __clib4->__timer_port->mp_SigBit ) | kill_wake;
	uint32 signals;

	SetSignal(0, wait_mask);
	/* After the clear, so that a request whose break came just before it is
	   not lost: exit() on another thread or in a SIGALRM handler */
	if (__clib4->__exit_requested && (struct Task *) __clib4->self == FindTask(NULL)) {
		__clib4->__exit_requested = FALSE;
		_exit(__clib4->__exit_value);
	}
	for (;;) {
		/* Also one that came before the bit was cleared */
		if (__kill_deliver(__clib4, 0, TRUE))
			break;

		__thread_wait_f(__clib4, THREAD_WAITS);
		signals = Wait(wait_mask);
		__thread_waited_f(__clib4);
		if (signals & SIGBREAKF_CTRL_C) {
			/* exit() on another thread, or in a SIGALRM handler (on the timer
			   process): leave with its value, not as a ^C break */
			if (__clib4->__exit_requested && (struct Task *) __clib4->self == FindTask(NULL)) {
				__clib4->__exit_requested = FALSE;
				_exit(__clib4->__exit_value);
			}
			SHOWMSG("Received SIGINT");
			raise(SIGINT);
			break;
		}
		if (signals & ~kill_wake) {
			/* A SIGALRM: a kill() that came with it is raised too */
			__kill_deliver(__clib4, 0, TRUE);
			break;
		}
	}
	/* Wait() has cleared _interrupting_alarm_signal: setting it again here would
	   end the next sleep() or usleep() at once */

	__set_errno_r(__clib4, EINTR);
	
	RETURN(-1);

    return -1;
}
