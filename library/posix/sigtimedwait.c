/*
 * $Id: sigtimedwait.c,v 1.1 2026-12-20 14:58:00 clib4devs Exp $
*/

#ifndef _SIGNAL_HEADERS_H
#include "signal_headers.h"
#endif /* _SIGNAL_HEADERS_H */

#ifndef PROTO_TIMER_H
#include <proto/timer.h>
#endif /* PROTO_TIMER_H */

#include <string.h>

/*
 * sigtimedwait() takes a signal of the set that is pending, or waits for one,
 * or for the timeout. The signals of the set are blocked while it waits, so
 * raise() (also from another thread, the SIGALRM of a timer process, or a
 * kill() from another program, raised at __check_abort_f()) keeps them
 * pending in local_raised_signals_blocked instead of running a handler, and
 * signals this thread (__sigwait_ring()). On the main process a kill() from
 * another program also rings __kill_wake_signal: one of the set is taken
 * from __kill_pending, one outside it that runs a handler ends the wait with
 * EINTR, as POSIX has it for a caught signal. The timeout is a timer.device
 * request of this call: no interval timer, so setitimer()/alarm() of the
 * program are left as they are.
 */

extern struct TimeRequest *TimeReq;

void
__sigwait_ring(struct _clib4 *__clib4, int sig) {
    struct __sigwaiter *sw;

    if (__clib4->__itimer_semaphore == NULL)
        return;

    ObtainSemaphore(__clib4->__itimer_semaphore);
    for (sw = (struct __sigwaiter *) __clib4->__sigwaiters.mlh_Head;
         sw->sw_Node.mln_Succ != NULL;
         sw = (struct __sigwaiter *) sw->sw_Node.mln_Succ) {
        if (sw->sw_Mask & (1U << sig))
            Signal(sw->sw_Task, sw->sw_Signal);
    }
    ReleaseSemaphore(__clib4->__itimer_semaphore);
}

/* Take the lowest pending signal of mask out of *pending; 0 if none */
static int
take_signal(volatile int *pending, uint32 mask) {
    int cur = __atomic_load_n(pending, __ATOMIC_SEQ_CST);

    while (((uint32) cur & mask) != 0) {
        int sig = __builtin_ctz((uint32) cur & mask);

        if (__atomic_compare_exchange_n(pending, &cur, (int) ((uint32) cur & ~(1U << sig)),
                                        FALSE, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
            return sig;
    }

    return 0;
}

static int
take_pending(struct _clib4 *__clib4, uint32 mask) {
    int sig = take_signal((volatile int *) &__clib4->local_raised_signals_blocked, mask);

    /* kill() from another program, before __check_abort_f() raised it */
    if (sig == 0 && (struct Task *) __clib4->self == FindTask(NULL))
        sig = take_signal((volatile int *) &__clib4->__kill_pending, mask);

    return sig;
}

int
sigtimedwait(const sigset_t *set, siginfo_t *info, const struct timespec *timeout) {
    struct _clib4 *__clib4 = __CLIB4;
    struct __sigwaiter waiter;
    struct MsgPort *timer_port = NULL;
    struct TimeRequest *tr = NULL;
    BOOL timer_sent = FALSE;
    BOOL timed_out = FALSE;
    BOOL interrupted = FALSE;
    BOOL ends = FALSE;
    int8 wait_signal = -1;
    uint32 mask, newly_blocked, kill_wake;
    int sig = 0, error = 0, this;

    ENTER();

    SHOWPOINTER(set);
    SHOWPOINTER(info);
    SHOWPOINTER(timeout);

    if (set == NULL) {
        __set_errno_r(__clib4, EFAULT);
        RETURN(-1);
        return -1;
    }

    if (timeout != NULL && (timeout->tv_sec < 0 || timeout->tv_nsec < 0 || timeout->tv_nsec >= 1000000000L)) {
        __set_errno_r(__clib4, EINVAL);
        RETURN(-1);
        return -1;
    }

    /* SIGKILL and SIGSTOP cannot be waited for */
    mask = (uint32) *set & ~((1U << SIGKILL) | (1U << SIGSTOP) | 1U);

    /* Pending already: no need to wait */
    sig = take_pending(__clib4, mask);
    if (sig != 0)
        goto out;

    /* A zero timeout polls */
    if (timeout != NULL && timeout->tv_sec == 0 && timeout->tv_nsec == 0) {
        error = EAGAIN;
        goto out;
    }

    wait_signal = AllocSignal(-1);
    if (wait_signal == -1) {
        error = EAGAIN;
        goto out;
    }

    if (timeout != NULL) {
        timer_port = AllocSysObjectTags(ASOT_PORT, TAG_DONE);
        if (timer_port != NULL && TimeReq != NULL)
            tr = AllocSysObjectTags(ASOT_IOREQUEST,
                                    ASOIOR_Duplicate, TimeReq,
                                    ASOIOR_Size, sizeof(struct TimeRequest),
                                    ASOIOR_ReplyPort, timer_port,
                                    TAG_END);
        if (tr == NULL) {
            error = EAGAIN;
            goto out;
        }
    }

    /* Signals raised from now on stay pending, and ring this thread */
    kill_wake = __kill_wake_mask(__clib4);
    waiter.sw_Task = FindTask(NULL);
    waiter.sw_Mask = mask;
    waiter.sw_Signal = 1U << wait_signal;
    SetSignal(0, waiter.sw_Signal);
    ObtainSemaphore(__clib4->__itimer_semaphore);
    AddTail((struct List *) &__clib4->__sigwaiters, (struct Node *) &waiter.sw_Node);
    ReleaseSemaphore(__clib4->__itimer_semaphore);
    newly_blocked = mask & ~(uint32) __atomic_fetch_or(&__clib4->__signals_blocked, (int) mask, __ATOMIC_SEQ_CST);

    if (tr != NULL) {
        /* Rounded up: 1 ns waits 1 us, not 0 */
        tr->Request.io_Command = TR_ADDREQUEST;
        tr->Time.Seconds = timeout->tv_sec + (timeout->tv_nsec + 999) / 1000000000L;
        tr->Time.Microseconds = ((timeout->tv_nsec + 999) / 1000) % 1000000;
        SendIO((struct IORequest *) tr);
        timer_sent = TRUE;
    }

    for (;;) {
        uint32 signals;

        sig = take_pending(__clib4, mask);
        if (sig != 0)
            break;
        /* From kill(), not in the set and with a handler: EINTR, the
           handler runs once this wait is undone (blocked ones stay pending) */
        if (__kill_deliver(__clib4, mask, FALSE)) {
            interrupted = TRUE;
            error = EINTR;
            break;
        }
        if (timed_out) {
            error = EAGAIN;
            break;
        }

        __thread_wait_f(__clib4, THREAD_WAITS);
        signals = Wait(waiter.sw_Signal | SIGBREAKF_CTRL_C | kill_wake | (tr != NULL ? 1U << timer_port->mp_SigBit : 0));

        ends = (BOOL) __thread_wait_f(__clib4, THREAD_WAITED);
        if (ends)
            break;

        if (tr != NULL && (signals & (1U << timer_port->mp_SigBit)) && CheckIO((struct IORequest *) tr) != NULL) {
            WaitIO((struct IORequest *) tr);
            timer_sent = FALSE;
            /* One more look at what is pending, then EAGAIN */
            timed_out = TRUE;
        }

        if (signals & SIGBREAKF_CTRL_C) {
            if (mask & (1U << SIGINT)) {
                sig = SIGINT;
                break;
            }
            /* Left for __check_abort() to see */
            SetSignal(SIGBREAKF_CTRL_C, SIGBREAKF_CTRL_C);
            error = EINTR;
            break;
        }
    }

    if (timer_sent) {
        if (CheckIO((struct IORequest *) tr) == NULL)
            AbortIO((struct IORequest *) tr);
        WaitIO((struct IORequest *) tr);
    }

    ObtainSemaphore(__clib4->__itimer_semaphore);
    Remove((struct Node *) &waiter.sw_Node);
    ReleaseSemaphore(__clib4->__itimer_semaphore);

    /* Unblock what this call blocked; what was raised meanwhile and is not
       taken is delivered now, as it would have been without the wait */
    __atomic_fetch_and(&__clib4->__signals_blocked, (int) ~newly_blocked, __ATOMIC_SEQ_CST);
    for (this = 1; this < NSIG; this++) {
        if ((newly_blocked & (1U << this)) &&
            take_signal((volatile int *) &__clib4->local_raised_signals_blocked, 1U << this) != 0)
            raise(this);
    }

out:

    if (tr != NULL)
        FreeSysObject(ASOT_IOREQUEST, tr);
    if (timer_port != NULL)
        FreeSysObject(ASOT_PORT, timer_port);
    if (wait_signal != -1) {
        SetSignal(0, 1U << wait_signal);
        FreeSignal(wait_signal);
    }

    if (ends)
        __thread_wait_f(__clib4, THREAD_ENDS);

    /* The handler of the signal that ended the wait runs once everything
       this call allocated is given back: it may longjmp() */
    if (interrupted)
        __kill_deliver(__clib4, 0, TRUE);

    if (sig == 0) {
        __set_errno_r(__clib4, error != 0 ? error : EAGAIN);
        RETURN(-1);
        return -1;
    }

    if (info != NULL) {
        memset(info, 0, sizeof(*info));
        info->si_signo = sig;
    }

    RETURN(sig);
    return sig;
}
