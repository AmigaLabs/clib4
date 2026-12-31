/*
 * $Id: unistd_time_delay.c,v 1.9 2006-04-05 08:39:45 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#ifndef PROTO_TIMER_H
#include <proto/timer.h>
#endif /* PROTO_TIMER_H */

/* amiga_dotimer.c is a different implementation and use a different timer.device
 * we can't use the same implementation because it pass a Unit parameter.
 * However SIGBREAKF_CTRL_C handling should be implemented in the same way
 */

extern struct TimeRequest *TimeReq;

/* Returns 0, ENOMEM, or EINTR when a SIGALRM (*by_alarm set, if given) or a
 * signal from kill() that ran a handler ended the delay early. A ^C also ends
 * it early, with 0 and *by_break set (if given): it is posted again for the
 * caller's __check_abort_f(), which runs the SIGINT handler, so only the
 * caller can tell whether a handler ran. */
int
__time_delay(ULONG timercmd, struct timeval *tv, BOOL *by_alarm, BOOL *by_break) {
    ENTER();
    ULONG wait_mask, kill_wake;
    int result = 0;
    struct _clib4 *__clib4 = __CLIB4;
    struct MsgPort *messagePort;
    struct TimeRequest *timeRequest;
    uint32 signals = 0;
    BOOL ends;

    DECLARE_TIMEZONEBASE_R(__clib4);

    if (by_alarm != NULL)
        *by_alarm = FALSE;
    if (by_break != NULL)
        *by_break = FALSE;

    /* kill() from another program rings kill_wake (main process only) */
    kill_wake = __kill_wake_mask(__clib4);

    /* Only a signal from now on interrupts this delay: one an earlier SIGALRM
       left (its handler has run, the timer process signalled while this thread
       was busy) must not end it at once. A kill() that came before is still
       pending in __kill_pending, and taken below. */
    SetSignal(0, SIGF_SINGLE | __clib4->_interrupting_alarm_signal | kill_wake);
    messagePort = AllocSysObjectTags(ASOT_PORT,
                                     ASOPORT_AllocSig, FALSE,
                                     ASOPORT_Signal,   SIGB_SINGLE,
                                     TAG_DONE);
    if (!messagePort)
        return ENOMEM;

    timeRequest = AllocSysObjectTags(ASOT_IOREQUEST,
                                     ASOIOR_Duplicate, TimeReq,
                                     ASOIOR_Size, sizeof(struct TimeRequest),
                                     ASOIOR_ReplyPort, messagePort,
                                     TAG_END);
    if (!timeRequest) {
        FreeSysObject(ASOT_PORT, messagePort);
        return ENOMEM;
    }

    timeRequest->Request.io_Command = timercmd;
    timeRequest->Time.Seconds = tv->tv_sec;
    timeRequest->Time.Microseconds = tv->tv_usec;

    SHOWMSG("Send IO Request");
	SendIO((struct IORequest *) timeRequest);

    wait_mask = __clib4->_interrupting_alarm_signal | SIGBREAKF_CTRL_C | ( 1L << messagePort->mp_SigBit ) | kill_wake;

    /* Wait for signals */
    SHOWMSG("Waiting for signal");
    __thread_wait_f(__clib4, THREAD_WAITS);
    for (;;) {
        /* A signal from kill() with a handler ends the delay; an ignored or
           blocked one does not */
        if (__kill_deliver(__clib4, 0, FALSE)) {
            SHOWMSG("A signal from kill() ran its handler");
            result = EINTR;
            break;
        }

        signals = Wait(wait_mask);
        if (signals & (SIGBREAKF_CTRL_C | __clib4->_interrupting_alarm_signal))
            break;
        /* The port signal is SIGF_SINGLE, which others use too */
        if (CheckIO((struct IORequest *) timeRequest) != NULL)
            break;
    }

    if (!CheckIO((struct IORequest *) timeRequest)) {
        /* If request is incomplete... */
        AbortIO((struct IORequest *) timeRequest);  /* break it */
    }
    WaitIO((struct IORequest *) timeRequest);
    ends = (BOOL) __thread_wait_f(__clib4, THREAD_WAITED);

    if (signals & __clib4->_interrupting_alarm_signal) {
        SHOWMSG("Received __clib4->_interrupting_alarm_signal");
        /* Return EINTR since the request has been interrupted by alarm */
        __set_errno_r(__clib4, EINTR);
        result = EINTR;
        if (by_alarm != NULL)
            /* A thread's cancel signal has the same number: no SIGALRM, for
             * which sleep() would end the program */
            *by_alarm = !__thread_wait_f(__clib4, THREAD_CANCELLED);
    } else if (signals & SIGBREAKF_CTRL_C) {
        SHOWMSG("Received SIGBREAKF_CTRL_C. Reset it to set state");
        /* Reset SIGBREAKF_CTRL_C to set state since __check_abort can
         * break the execution
         */
        SetSignal(SIGBREAKF_CTRL_C, SIGBREAKF_CTRL_C);
        if (by_break != NULL)
            *by_break = TRUE;
    }

    SHOWVALUE(timeRequest->Time.Seconds);
    SHOWVALUE(timeRequest->Time.Microseconds);
    tv->tv_sec = timeRequest->Time.Seconds;
    tv->tv_usec = timeRequest->Time.Microseconds;

    FreeSysObject(ASOT_IOREQUEST, timeRequest);
    FreeSysObject(ASOT_PORT, messagePort);

    if (ends)
        __thread_wait_f(__clib4, THREAD_ENDS);

    /* Its handler runs now that the timer request is done with */
    if (result == EINTR && !(signals & __clib4->_interrupting_alarm_signal)) {
        __kill_deliver(__clib4, 0, TRUE);
        __set_errno_r(__clib4, EINTR);
    }

    RETURN(result);
    return result;
}
