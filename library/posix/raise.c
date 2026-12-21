/*
 * $Id: signal_raise.c,v 1.11 2023-09-12 12:04:24 clib4devs Exp $
*/

#ifndef _SIGNAL_HEADERS_H
#include "signal_headers.h"
#endif /* _SIGNAL_HEADERS_H */

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#include "pthread/common.h"

int
raise(int sig) {
    ENTER();

    struct _clib4 *__clib4 = __CLIB4;
    int result = ERROR;
    SHOWVALUE(sig);

    /* This has to be a well-known and supported signal. 0 is a valid signal*/
    if (sig < 0 || sig >= NSIG) {
        SHOWMSG("unknown signal number");

        __set_errno_r(__clib4, EINVAL);
        goto out;
    }

    /* If sig is 0 just set result to OK and go out */
    if (sig == 0) {
        result = OK;
        goto out;
    }

    /* Can we deliver the signal? */
    if ((FLAG_IS_CLEAR(__clib4->__signals_blocked, sigmask(sig)) && FLAG_IS_CLEAR(__clib4->local_signals_blocked, sigmask(sig))) || sig == SIGKILL) {
        signal_handler_t handler;

        /* Which handler is installed for this signal? */
        handler = __clib4->__signal_handler_table[sig - SIGHUP];

        /* Should we ignore this signal? */
        if (handler != SIG_IGN) {
            /* Block delivery of this signal to prevent recursion. */
            SHOWMSG("Blocking signal if it isn't a kill signal");
            /* Atomic: a SIGALRM handler runs on the timer process, maybe
               on another core, while this one raises another signal */
            if (sig != SIGINT && sig != SIGTERM && sig != SIGKILL)
                __atomic_fetch_or(&__clib4->local_signals_blocked, sigmask(sig), __ATOMIC_SEQ_CST);

            /* The default behaviour is to drop into abort(), or do something very much like it. */
            if (handler == SIG_DFL) {
                SHOWMSG("this is the default handler");

                if (sig == SIGINT || sig == SIGTERM || sig == SIGKILL) {
                    __set_errno_r(__clib4, EINTR);
                    /* End the timer of this thread, if it has one */
                    killitimer();

                    char break_string[80];

                    /* Turn off ^C checking for good. */
                    __clib4->__check_abort_enabled = FALSE;

                    Fault(ERROR_BREAK, NULL, break_string, (LONG) sizeof(break_string));

                    __print_termination_message(break_string);

                    SHOWMSG("bye, bye...");

                    /* Run the functions registered with atexit() before terminating.
                       The list is emptied as it is processed, so it is safe if
                       abort() already ran it. */
                    __exit_trap_trigger();

                    /* Drop straight into abort(), which might call signal()
                       again but is otherwise guaranteed to eventually
                       land us in _exit(). */
                    __abort();
                }
                /* If we have a SIGALRM without associated handler send the _interrupting_alarm_signal */
                if (sig == SIGALRM) {
                    /* SIGALRM is not blocked here: that would keep every later
                       alarm() and setitimer() from reaching the program.
                       Since we got a signal we interrrupt every sleep function like nanosleep */
                    Signal((struct Task *) __clib4->self, __clib4->_interrupting_alarm_signal);
                }
            }
            else if (handler == SIG_ERR) {
                __set_errno_r(__clib4, EINVAL);
                result = ERROR;
                goto out;
            }
            else {
                if (*handler != NULL) {
                    /* Read before the call: SA_RESETHAND clears the action */
                    BOOL restart = (__clib4->action_array[sig].sa_flags & SA_RESTART) != 0;

                    SHOWMSG("Calling the handler");
                    (*handler)(sig);
                    __clib4->__signals_caught++;
                    if (!restart)
                        __clib4->__signals_interrupting++;

                    /* The handler returned: what was going on carries on, so a read that
                       then succeeds leaves errno alone. */
                    if (sig == SIGINT || sig == SIGTERM || sig == SIGKILL)
                        SetSignal(0, SIGBREAKF_CTRL_C);

                    SHOWMSG("done.");
                }
            }

            /* Unblock signal delivery again. */
            SHOWMSG("Unblocking signal");
            __atomic_fetch_and(&__clib4->local_signals_blocked, ~sigmask(sig), __ATOMIC_SEQ_CST);
        }
        else {
            if (sig == SIGINT || sig == SIGTERM || sig == SIGKILL) {
                // Reset the signal bit cleared by __check_abort()
                SetSignal(SIGBREAKF_CTRL_C, SIGBREAKF_CTRL_C);
            }
        }
    } else {
        SHOWMSG("that signal is blocked, remeber that signal was blocked, for sigwaitinfo" );
		__atomic_fetch_or(&__clib4->local_raised_signals_blocked, sigmask(sig), __ATOMIC_SEQ_CST);
		/* A thread in sigtimedwait() for it takes it now */
		__sigwait_ring(__clib4, sig);
    }

    result = OK;

out:

    RETURN(result);
    return (result);
}
