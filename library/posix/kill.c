/*
 * $Id: signal_kill.c,v 1.8 2006-04-05 08:39:45 clib4devs Exp $
*/

#ifndef _SIGNAL_HEADERS_H
#include "signal_headers.h"
#endif /* _SIGNAL_HEADERS_H */

#include <unistd.h>

/* kill() to another clib4 program: mark the signal pending in its context
 * and ring its main process with __kill_wake_signal, which ends a pause(),
 * sigsuspend(), sleep, sigtimedwait() or select()/poll() it is waiting in;
 * otherwise it raises the signal at its next __check_abort_f(). Runs as the
 * ProcessScan() hook, so the process is in DOS's list while it runs (the
 * Process stays valid for the Signal()); the Forbid() keeps the target from
 * running meanwhile, and a program that is ending clears
 * __fully_initialized before it frees the wake signal and pr_UID before it
 * frees its context. */
struct kill_target {
    uint32 pid;
    int signal_number;
    BOOL found;
    BOOL delivered;
};

static int32
kill_hook_function(struct Hook *hook, struct kill_target *target, struct Process *process) {
    struct _clib4 *other;

    if (process->pr_ProcessID != target->pid)
        return 0;

    target->found = TRUE;

    Forbid();
    other = (struct _clib4 *) process->pr_UID;
    if (other != NULL && TypeOfMem(other) != 0 &&
        other->self == (struct Process *) process && other->__fully_initialized) {
        uint32 wake = other->__kill_wake_signal;

        __atomic_fetch_or(&other->__kill_pending, 1U << target->signal_number, __ATOMIC_SEQ_CST);
        /* After the pending bit: the woken process must find it */
        if (wake != 0)
            Signal((struct Task *) process, wake);
        target->delivered = TRUE;
    }
    Permit();

    (void) hook;
    return 1;
}

/* Raise, on the main process, the signals kill() from another program left
 * pending that can be taken now: not in keep, not blocked. TRUE when one of
 * them has a handler (a function: not SIG_IGN or SIG_DFL), which is what
 * ends pause(), sigsuspend(), the sleeps and select()/poll() with EINTR, as
 * a caught signal does. Blocked ones stay pending for __check_abort_f().
 *
 * With run_handlers FALSE only the ones without a handler are raised now,
 * and the ones with a handler stay pending: for a caller that has to undo
 * what it set up first (a timer request in flight, a waiter on a list), as
 * the handler may longjmp() out of it; it calls again with TRUE after. */
BOOL
__kill_deliver(struct _clib4 *__clib4, uint32 keep, BOOL run_handlers) {
    uint32 cur, take, handled;
    int sig;

    if (__clib4->__kill_pending == 0 || (struct Task *) __clib4->self != FindTask(NULL))
        return FALSE;

    cur = __atomic_load_n(&__clib4->__kill_pending, __ATOMIC_SEQ_CST);
    do {
        take = cur & ~keep & ~(uint32) (__clib4->__signals_blocked | __clib4->local_signals_blocked);
        handled = 0;
        for (sig = SIGHUP; sig < NSIG && sig < 32; sig++) {
            signal_handler_t handler = __clib4->__signal_handler_table[sig - SIGHUP];

            if ((take & (1U << sig)) && handler != SIG_IGN && handler != SIG_DFL && handler != SIG_ERR)
                handled |= 1U << sig;
        }
        if (!run_handlers)
            take &= ~handled;
        if (take == 0)
            return handled != 0;
    } while (!__atomic_compare_exchange_n(&__clib4->__kill_pending, &cur, cur & ~take,
                                          FALSE, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));

    for (sig = SIGHUP; sig < NSIG && sig < 32; sig++) {
        if (take & (1U << sig))
            raise(sig);
    }

    return handled != 0;
}

int
kill(pid_t pid, int signal_number) {
    struct Process *cli_process;
    int result = ERROR;

    ENTER();

    SHOWVALUE(pid);
    SHOWVALUE(signal_number);

    if (signal_number < 0 || signal_number >= NSIG) {
        __set_errno(EINVAL);
        return result;
    }

    if (pid > 0) {
        if (pid == getpid()) {
            struct _clib4 *__clib4 = __CLIB4;

            SHOWMSG("This is a kill for our process");
            if (signal_number != 0 && signal_number < 32 && __clib4->self != NULL &&
                __clib4->__kill_wake_signal != 0 && (struct Task *) __clib4->self != FindTask(NULL)) {
                /* From another thread: the signal is for the process, so it
                 * is left pending for the main process as a kill() from
                 * another program is, and rings it: a pause(), sigsuspend(),
                 * sleep or wait there ends, and otherwise it is raised at the
                 * next __check_abort_f(). */
                __atomic_fetch_or(&__clib4->__kill_pending, 1U << signal_number, __ATOMIC_SEQ_CST);
                Signal((struct Task *) __clib4->self, __clib4->__kill_wake_signal);
                result = 0;
            } else {
                result = raise(signal_number);
            }
            SHOWVALUE(result);
        } else {
            SHOWMSG("This is a kill for a different process. Search it");
            struct Hook h = {{NULL, NULL}, (HOOKFUNC) processscan_hook_function, NULL, NULL};

            int32 process = ProcessScan(&h, (CONST_APTR) pid, 0);
            if (process > 0) {
                cli_process = (struct Process *) process;

                SHOWMSG("found the process");

                result = 0;

                if (signal_number == SIGTERM || signal_number == SIGINT || signal_number == SIGQUIT || signal_number == SIGKILL) {
                    Signal((struct Task *) cli_process, SIGBREAKF_CTRL_C);
                } else if (signal_number != 0) {
                    /* Any other signal reaches a clib4 program as that signal;
                     * anything else cannot take it. */
                    struct kill_target target = {pid, signal_number, FALSE, FALSE};
                    struct Hook kh = {{NULL, NULL}, (HOOKFUNC) kill_hook_function, NULL, NULL};

                    ProcessScan(&kh, (CONST_APTR) &target, 0);
                    if (!target.delivered) {
                        SHOWMSG("not a clib4 program: cannot deliver this signal");
                        __set_errno(EPERM);
                        result = ERROR;
                    }
                }
            } else {
                SHOWMSG("didn't find the process");

                __set_errno(ESRCH);
            }
        }
    }

    RETURN(result);
    return (result);
}
