/*
 * $Id: time_itimer_tasks.c,v 1.1 2026-12-20 08:39:45 clib4devs Exp $
*/

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#ifndef PROTO_TIMER_H
#include <proto/timer.h>
#endif /* PROTO_TIMER_H */

#ifndef _SIGNAL_HEADERS_H
#include "signal_headers.h"
#endif /* _SIGNAL_HEADERS_H */

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

/*
 * The ITIMER_REAL timer of a thread is a process of its own (ITIMER_TASK),
 * created by the first setitimer()/alarm() of that thread (setitimer.c).
 *
 * - The process owns its TimeRequest: nobody else sends, aborts or reads it.
 * - The owner thread changes the timer only through messages (struct
 *   itimer_msg) that it sends and waits for, so when setitimer() returns the
 *   process has already taken the new value, and after setitimer() with 0 0
 *   it raises no more SIGALRM.
 * - A one-shot timer (it_interval 0 0) is not sent again when it expires:
 *   timer.device zeroes the time of a request it returns, so sending it again
 *   would expire at once, over and over. The process stays, disarmed, until
 *   it is armed again or told to end: it ends only on ITIMER_CMD_QUIT (or
 *   SIGBREAKF_CTRL_F from libpthread.a of older releases), so the owner's node
 *   never points at a process that has gone.
 * - SIGALRM is raised here, on this process: a handler runs here, while the
 *   owner thread runs on (maybe on another core). Then the owner is signalled
 *   with _interrupting_alarm_signal, which ends its pause(), sleep() and the
 *   like with EINTR. A blocked SIGALRM stays pending (raise() keeps it), and
 *   the timer goes on, as POSIX has it.
 * - A handler here may call setitimer()/alarm()/getitimer(): setitimer.c sees
 *   that it runs on the timer process and leaves the new value in tn_New,
 *   which is armed as soon as the handler returns.
 * - tn_Expire and tn_Value (read by getitimer() and the old value of
 *   setitimer()) change under __itimer_semaphore.
 */

extern struct TimeRequest *TimeReq;

/*
 * exit()/_exit()/abort() in a SIGALRM handler runs on the timer process. It
 * must not end that process with RemTask() as it ends another thread: the
 * owner would then wait forever for the reply to ITIMER_CMD_QUIT when it
 * ends. So the timer process asks the main process to leave (as _exit() on a
 * thread does, __exit_requested) and goes back into its own loop, disarmed,
 * where it waits for ITIMER_CMD_QUIT like any timer.
 */
void
__itimer_exit_from_handler(struct _clib4 *__clib4, int return_code) {
    struct Task *me = FindTask(NULL);
    struct TimerNode *node;
    void *jmp = NULL;

    if (__clib4 == NULL || __clib4->__itimer_semaphore == NULL)
        return;

    ObtainSemaphore(__clib4->__itimer_semaphore);
    for (node = (struct TimerNode *) __clib4->tmr_real_list.mlh_Head;
         node->tn_Node.mln_Succ != NULL;
         node = (struct TimerNode *) node->tn_Node.mln_Succ) {
        if ((struct Task *) node->tn_Process == me) {
            jmp = node->tn_ExitJmp;
            break;
        }
    }
    ReleaseSemaphore(__clib4->__itimer_semaphore);

    /* Not a timer process, or not in a handler */
    if (jmp == NULL)
        return;

    /* The main process leaves with this value at its next __check_abort_f(),
       pause() or pthread_join(); this call does not return to _exit() */
    __clib4->__exit_value = return_code;
    __clib4->__exit_requested = TRUE;
    Signal((struct Task *) __clib4->self, SIGBREAKF_CTRL_C);

    /* raise() blocked SIGALRM while the handler runs, and does not get to
       unblock it */
    __atomic_fetch_and(&__clib4->local_signals_blocked, ~sigmask(SIGALRM), __ATOMIC_SEQ_CST);
    longjmp(*(jmp_buf *) jmp, 1);
}

/* Raise SIGALRM here. FALSE if the handler called exit(). */
static BOOL
itimer_raise(struct TimerNode *node) {
    jmp_buf exit_jmp;

    if (setjmp(exit_jmp) != 0) {
        node->tn_ExitJmp = NULL;
        return FALSE;
    }

    node->tn_ExitJmp = &exit_jmp;
    raise(SIGALRM);
    node->tn_ExitJmp = NULL;

    return TRUE;
}

static BOOL
tv_isset(const struct timeval *tv) {
    return tv->tv_sec != 0 || tv->tv_usec != 0;
}

void
__itimer_uptime(struct _clib4 *__clib4, struct timeval *tv) {
    DECLARE_TIMERBASE_R(__clib4);
    struct TimeVal t = {0, 0};

    if (ITimer != NULL)
        GetUpTime(&t);
    tv->tv_sec = t.Seconds;
    tv->tv_usec = t.Microseconds;
}

/* The time left until the next expiry, and the interval. Under __itimer_semaphore. */
void
__itimer_get(struct _clib4 *__clib4, struct TimerNode *node, struct itimerval *value) {
    struct timeval now;
    int64_t left;

    value->it_interval = node->tn_Value.it_interval;
    value->it_value.tv_sec = 0;
    value->it_value.tv_usec = 0;
    if (!tv_isset(&node->tn_Expire))
        return;

    __itimer_uptime(__clib4, &now);
    left = ((int64_t) node->tn_Expire.tv_sec - (int64_t) now.tv_sec) * 1000000 +
           ((int64_t) node->tn_Expire.tv_usec - (int64_t) now.tv_usec);
    /* Armed, and due: not 0 0, which would say disarmed */
    if (left < 1)
        left = 1;
    value->it_value.tv_sec = (time_t) (left / 1000000);
    value->it_value.tv_usec = (suseconds_t) (left % 1000000);
}

/* Under __itimer_semaphore */
static void
itimer_disarm(struct TimerNode *node, struct TimeRequest *tr, BOOL *armed) {
    if (*armed) {
        if (!CheckIO((struct IORequest *) tr))
            AbortIO((struct IORequest *) tr);
        WaitIO((struct IORequest *) tr);
        *armed = FALSE;
    }
    node->tn_Expire.tv_sec = 0;
    node->tn_Expire.tv_usec = 0;
}

/* Under __itimer_semaphore, disarmed */
static void
itimer_arm(struct _clib4 *__clib4, struct TimerNode *node, struct TimeRequest *tr, BOOL *armed, const struct timeval *tv) {
    struct timeval now;

    if (!tv_isset(tv))
        return;

    __itimer_uptime(__clib4, &now);
    node->tn_Expire.tv_sec = now.tv_sec + tv->tv_sec + (now.tv_usec + tv->tv_usec) / 1000000;
    node->tn_Expire.tv_usec = (now.tv_usec + tv->tv_usec) % 1000000;

    tr->Request.io_Command = TR_ADDREQUEST;
    tr->Time.Seconds = tv->tv_sec;
    tr->Time.Microseconds = tv->tv_usec;
    SetSignal(0, 1L << tr->Request.io_Message.mn_ReplyPort->mp_SigBit);
    SendIO((struct IORequest *) tr);
    *armed = TRUE;
}

int
itimer_real_task(void) {
    struct Process *thisTask = (struct Process *) FindTask(NULL);
    struct TimerNode *node = (struct TimerNode *) thisTask->pr_Task.tc_UserData;
    struct _clib4 *__clib4 = __CLIB4;
    struct itimer_msg *start = (struct itimer_msg *) node->tn_Startup;
    struct itimer_msg *quit = NULL;
    struct MsgPort *port = NULL;
    struct MsgPort *timer_port = NULL;
    struct TimeRequest *tr = NULL;
    BOOL armed = FALSE;
    BOOL legacy_stop = FALSE;
    BOOL exiting = FALSE;   /* A handler called exit(): the program is ending */
    uint32 port_mask, timer_mask;

    ENTER();

    /* The owner waits for this process to end by this */
    node->tn_ProcessID = thisTask->pr_ProcessID;

    port = AllocSysObjectTags(ASOT_PORT, TAG_DONE);
    timer_port = AllocSysObjectTags(ASOT_PORT, TAG_DONE);
    if (port != NULL && timer_port != NULL && TimeReq != NULL)
        tr = AllocSysObjectTags(ASOT_IOREQUEST,
                                ASOIOR_Duplicate, TimeReq,
                                ASOIOR_Size, sizeof(struct TimeRequest),
                                ASOIOR_ReplyPort, timer_port,
                                TAG_END);
    if (tr == NULL) {
        if (timer_port != NULL)
            FreeSysObject(ASOT_PORT, timer_port);
        if (port != NULL)
            FreeSysObject(ASOT_PORT, port);
        start->im_Command = 0;
        ReplyMsg(&start->im_Message);
        RETURN(RETURN_FAIL);
        return RETURN_FAIL;
    }

    port_mask = 1L << port->mp_SigBit;
    timer_mask = 1L << timer_port->mp_SigBit;

    ObtainSemaphore(__clib4->__itimer_semaphore);
    node->tn_Process = thisTask;
    node->tn_Port = port;
    node->tn_Value.it_interval = start->im_Value.it_interval;
    itimer_arm(__clib4, node, tr, &armed, &start->im_Value.it_value);
    ReleaseSemaphore(__clib4->__itimer_semaphore);

    start->im_Command = ITIMER_CMD_STARTED;
    ReplyMsg(&start->im_Message);
    start = NULL;

    while (quit == NULL) {
        struct itimer_msg *msg;
        uint32 signals = Wait(port_mask | timer_mask | SIGBREAKF_CTRL_F);

        if (signals & SIGBREAKF_CTRL_F) {
            /* libpthread.a of an older release ends the timer of a thread so,
             * and then removes the node itself. */
            legacy_stop = TRUE;
            break;
        }

        if (armed && CheckIO((struct IORequest *) tr) != NULL) {
            WaitIO((struct IORequest *) tr);
            armed = FALSE;

            /* Periodic: arm the next period first, so the handler's time does not add up */
            ObtainSemaphore(__clib4->__itimer_semaphore);
            node->tn_Expire.tv_sec = 0;
            node->tn_Expire.tv_usec = 0;
            itimer_arm(__clib4, node, tr, &armed, &node->tn_Value.it_interval);
            ReleaseSemaphore(__clib4->__itimer_semaphore);

            SHOWMSG("Raise SIGALRM");
            if (!itimer_raise(node)) {
                /* The handler called exit(). No more SIGALRM (armed stays
                   FALSE from now on): wait for ITIMER_CMD_QUIT. */
                exiting = TRUE;
                ObtainSemaphore(__clib4->__itimer_semaphore);
                node->tn_Changed = FALSE;
                itimer_disarm(node, tr, &armed);
                ReleaseSemaphore(__clib4->__itimer_semaphore);
            }
            /* A blocked SIGALRM stays pending and interrupts nothing */
            else if (FLAG_IS_CLEAR(__clib4->__signals_blocked, sigmask(SIGALRM)) &&
                __clib4->__signal_handler_table[SIGALRM - SIGHUP] != SIG_IGN &&
                node->tn_Owner != NULL)
                Signal(node->tn_Owner, __clib4->_interrupting_alarm_signal);

            /* The handler called setitimer()/alarm() */
            ObtainSemaphore(__clib4->__itimer_semaphore);
            if (node->tn_Changed) {
                node->tn_Changed = FALSE;
                itimer_disarm(node, tr, &armed);
                node->tn_Value.it_interval = node->tn_New.it_interval;
                itimer_arm(__clib4, node, tr, &armed, &node->tn_New.it_value);
            }
            ReleaseSemaphore(__clib4->__itimer_semaphore);
        }

        while ((msg = (struct itimer_msg *) GetMsg(port)) != NULL) {
            if (msg->im_Command == ITIMER_CMD_QUIT) {
                quit = msg;
                continue;
            }

            if (msg->im_Command == ITIMER_CMD_SET) {
                struct itimerval old;

                ObtainSemaphore(__clib4->__itimer_semaphore);
                __itimer_get(__clib4, node, &old);
                itimer_disarm(node, tr, &armed);
                node->tn_Changed = FALSE;
                node->tn_Value.it_interval = msg->im_Value.it_interval;
                if (!exiting)
                    itimer_arm(__clib4, node, tr, &armed, &msg->im_Value.it_value);
                ReleaseSemaphore(__clib4->__itimer_semaphore);

                msg->im_Value = old;
            }
            ReplyMsg(&msg->im_Message);
        }
    }

    ObtainSemaphore(__clib4->__itimer_semaphore);
    itimer_disarm(node, tr, &armed);
    node->tn_Port = NULL;
    ReleaseSemaphore(__clib4->__itimer_semaphore);

    FreeSysObject(ASOT_IOREQUEST, tr);
    FreeSysObject(ASOT_PORT, timer_port);
    /* The owner sends nothing more once it sent ITIMER_CMD_QUIT */
    FreeSysObject(ASOT_PORT, port);

    /* The last act: the owner frees the node, and waits for this process to end */
    if (quit != NULL)
        ReplyMsg(&quit->im_Message);
    (void) legacy_stop;

    RETURN(RETURN_OK);
    return RETURN_OK;
}
