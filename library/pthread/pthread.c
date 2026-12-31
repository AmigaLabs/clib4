/*
  $Id: pthread.c,v 1.00 2022-07-18 12:09:49 clib4devs Exp $

  Copyright (C) 2014 Szilard Biro
  Copyright (C) 2018 Harry Sintonen
  Copyright (C) 2019 Stefan "Bebbo" Franke - AmigaOS 3 port

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/

#define __USE_OLD_TIMEVAL__
#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#ifndef _STDLIB_CONSTRUCTOR_H
#include "stdlib_constructor.h"
#endif /* _STDLIB_CONSTRUCTOR_H */

#include "common.h"
#include "pthread.h"
#include "../stdio/stdio_internal.h"
#include "../shared_library/interface.h"

int __pthread_init_func(void);
void __pthread_exit_func(void);
/*
 * Before the constructors of libstdc++ (GCC 13 and newer give that of iostream
 * the priority 90) and of the program, and after their destructors: with
 * -athread=pthread they take a mutex already. The priorities up to 100 are for
 * the implementation, which this library is a part of.
 */
#define PTHREAD_INIT_PRIORITY 50
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wprio-ctor-dtor"
void __attribute__((constructor(PTHREAD_INIT_PRIORITY), used)) __pthread_init();
void __attribute__((destructor(PTHREAD_INIT_PRIORITY), used)) __pthread_exit();
#pragma GCC diagnostic pop

struct MinList join_list;
ThreadInfo threads[PTHREAD_THREADS_MAX];
APTR thread_sem = NULL;
/* The CPU time of the threads that have ended, in time base ticks (thread_sem) */
uint64 __pthread_cpu_ended = 0;

/* The CPU time of the threads but the main one, ended ones included: for
 * clock(), getrusage() and CLOCK_PROCESS_CPUTIME_ID (dos.h __cpu_threads_hook). */
static uint64
__pthread_cpu_ticks(void) {
    uint64 ticks;
    int i;

    MutexObtain(thread_sem);
    ticks = __pthread_cpu_ended;
    for (i = PTHREAD_FIRST_THREAD_SLOT; i < PTHREAD_THREADS_MAX; i++) {
        if (threads[i].cpu.counting)
            ticks += __cpu_clock_ticks(&threads[i].cpu);
    }
    MutexRelease(thread_sem);

    return ticks;
}
APTR tls_sem = NULL;
TLSKey tlskeys[PTHREAD_KEYS_MAX];

APTR timerMutex = NULL;
struct TimeRequest *timedTimerIO = NULL;
struct MsgPort *timedTimerPort = NULL;

struct Library *_DOSBase = NULL;
struct DOSIFace *_IDOS = NULL;

//
// Private common functions
//
int
_pthread_mutex_init(pthread_mutex_t *mutex, const pthread_mutexattr_t *attr, BOOL staticinit) {
    ENTER();

    if (mutex == NULL)
        return EINVAL;
    BOOL recursive = FALSE;
    SHOWPOINTER(mutex);

    if (attr)
        mutex->kind = attr->kind;
    else if (!staticinit)
        mutex->kind = PTHREAD_MUTEX_DEFAULT;

    if (MUTEX_KIND(mutex) == PTHREAD_MUTEX_RECURSIVE)
        recursive = TRUE;

    SHOWMSG("Allocating mutex");
    APTR mx = AllocSysObjectTags(ASOT_MUTEX, ASOMUTEX_Recursive, recursive, TAG_DONE);
    SHOWPOINTER(mx);
    /* Check for allocation failure — NULL return on OOM would crash on
     * subsequent MutexObtain(NULL). */
    if (mx == NULL) {
        LEAVE();
        return ENOMEM;
    }

	mutex->owner = NULL;
    mutex->incond = 0;
    /* The exec mutex goes in last: a thread that finds it there uses the
     * fields above. */
    __sync_synchronize();
    mutex->mutex = mx;

    LEAVE();
    return 0;
}

/*
 * A mutex, condition or rwlock set up by its static initializer is made
 * on first use. Two threads using it for the first time at once must
 * both end up with the same one: each would otherwise make its own, and
 * a mutex made twice excludes nobody, a condition made twice loses the
 * waiters queued on the first. So the making is done under thread_sem,
 * by whichever thread gets there first, and the others use it.
 */
int
_pthread_mutex_lazy_init(pthread_mutex_t *mutex) {
    int ret = 0;

    MutexObtain(thread_sem);
    if (mutex->mutex == NULL)
        ret = _pthread_mutex_init(mutex, NULL, TRUE);
    MutexRelease(thread_sem);
    return ret;
}

void
_pthread_cond_lazy_init(pthread_cond_t *cond) {
    MutexObtain(thread_sem);
    if (SemaphoreIsInvalid(cond->semaphore))
        pthread_cond_init(cond, NULL);
    MutexRelease(thread_sem);
}

void
_pthread_rwlock_lazy_init(pthread_rwlock_t *lock) {
    MutexObtain(thread_sem);
    if (SemaphoreIsInvalid(lock->semaphore))
        pthread_rwlock_init(lock, NULL);
    MutexRelease(thread_sem);
}

static void timespec_sub(struct timespec *ts1, const struct timespec *ts2, const struct timespec *ts3) {
    ts1->tv_sec = ts2->tv_sec - ts3->tv_sec;
    ts1->tv_nsec = ts2->tv_nsec - ts3->tv_nsec;
    while (ts1->tv_nsec < 0) {
        ts1->tv_sec--;
        ts1->tv_nsec += 1000000000L;
    }
    while (ts1->tv_nsec >= 1000000000L) {
        ts1->tv_sec++;
        ts1->tv_nsec -= 1000000000L;
    }
}

static void CondWaitCleanupHandler(void *arg) {
    CondWaitCleanup *ctx = (CondWaitCleanup *) arg;

    /* Remove the waiter node from the condvar's list, unless a signal
       already did: then the condition may be destroyed by now. */
    if (!ctx->waiter->signalled) {
        ObtainSemaphore(ctx->cond->semaphore);
        if (!ctx->waiter->signalled)
            Remove((struct Node *) ctx->waiter);
        ReleaseSemaphore(ctx->cond->semaphore);
    }

    /* Free the signal bit */
    if (ctx->waiter->sigbit != SIGB_COND_FALLBACK)
        FreeSignal(ctx->waiter->sigbit);

    /* Abort and reset per-thread timer if active (don't close — it's reusable) */
    if (ctx->timerio != NULL) {
        if (!CheckIO(ctx->timerio))
            AbortIO(ctx->timerio);
        WaitIO(ctx->timerio);
        /*
         * Mark the IORequest as "quick-complete" so that any subsequent
         * WaitIO (e.g. in StarterFunc's cleanup) returns immediately without
         * calling Remove() on the already-munged mn_Node.  SendIO() clears
         * IOF_QUICK before the next request, so this is safe to reuse.
         */
        ctx->timerio->io_Flags |= IOF_QUICK;
    }

    /* POSIX: mutex must be re-acquired when cancelled during cond_wait */
    pthread_mutex_lock(ctx->mutex);
    ctx->mutex->incond--;
}

/* AttemptSemaphoreWithSignal() and its shared form came with exec V53.77 */
static BOOL
semaphore_with_signal(void) {
    const struct Library *exec = (const struct Library *) SysBase;

    return (BOOL) (exec->lib_Version > 53 || (exec->lib_Version == 53 && exec->lib_Revision >= 77));
}

/* A read-write lock's semaphore: waited for as pthread_mutex_lock() waits */
void
_pthread_obtain_sema(struct SignalSemaphore *sema, int shared) {
    ThreadInfo *inf = GetCurrentThreadInfo();
    ULONG owed = 0, sigs;

    if (inf == NULL || inf == &threads[0] || inf->cancel_signal_mask == 0 || !semaphore_with_signal()) {
        if (shared == SM_SHARED)
            ObtainSemaphoreShared(sema);
        else
            ObtainSemaphore(sema);
        return;
    }
    __pthread_wait_begin(inf);
    do {
        sigs = shared == SM_SHARED ? AttemptSemaphoreSharedWithSignal(sema, inf->cancel_signal_mask)
                                   : AttemptSemaphoreWithSignal(sema, inf->cancel_signal_mask);
        if (sigs != 0) {
            owed |= sigs;
            SetSignal(0, sigs);
        }
    } while (sigs != 0 && !__pthread_wait_over());
    if (__pthread_wait_end(inf))
        __pthread_end_now(inf);
    /* A thread that is already ending is not ended here */
    if (sigs != 0) {
        if (shared == SM_SHARED)
            ObtainSemaphoreShared(sema);
        else
            ObtainSemaphore(sema);
    }
    if (owed != 0)
        Signal((struct Task *) inf->task, owed);
}

int
_pthread_obtain_sema_timed(struct SignalSemaphore *sema, const struct timespec *abstime, int shared) {
    struct Task *task;
    ThreadInfo *inf;

    if (sema == NULL || abstime == NULL)
        return EINVAL;

    task = FindTask(NULL);
    inf = GetCurrentThreadInfo();

    for (;;) {
        ULONG ret;
        struct timespec now;

        ret = (shared == SM_SHARED) ? AttemptSemaphoreShared(sema) : AttemptSemaphore(sema);
        if (ret == TRUE)
            return 0;

        clock_gettime(CLOCK_REALTIME, &now);
        if ((now.tv_sec > abstime->tv_sec) ||
            (now.tv_sec == abstime->tv_sec && now.tv_nsec >= abstime->tv_nsec)) {
            return ETIMEDOUT;
        }

        if (inf)
            pthread_testcancel();

        if (SetSignal(0, 0) & SIGBREAKF_CTRL_C) {
            pthread_testcancel();
            Signal(task, SIGBREAKF_CTRL_C);
        }

        /* 1 tick granularity keeps implementation simple and avoids Procure/Vacate races. */
        __pthread_wait_begin(inf);
        Delay(1);
        if (__pthread_wait_end(inf))
            __pthread_end_now(inf);
    }
}

void
_pthread_clear_threadinfo(ThreadInfo *inf) {
    D(("_pthread_clear_threadinfo: ENTER\n"));

    /* NEVER clear threads[0] - it's reserved for main thread! */
    if (inf == &threads[0]) {
        D(("_pthread_clear_threadinfo: WARNING - attempted to clear threads[0] (main thread), skipping!\n"));
        return;
    }

    /*
     * If the per-thread timer device was lazily opened and never closed
     * (e.g. the thread exited via a non-standard path, or StarterFunc's
     * cleanup was skipped), close it here before zeroing the structure.
     *
     * This is critical when kernel "munge" is active: without this step
     * the slot is recycled with timerOpen=FALSE but the inline timerPort /
     * timerIO structs still contain stale pointers (timerPort.mp_SigTask
     * → dead task, io_Message.mn_ReplyPort → stale port).  The next
     * OpenTimerDevice on the recycled slot re-initialises those fields,
     * but the kernel can deliver a reply to the old, munged address before
     * the initialisation completes, triggering a DSI at 0xCCCCCCxx.
     */
    if (inf->timerOpen) {
        D(("_pthread_clear_threadinfo: closing stale timer device for slot (timerOpen=TRUE)\n"));
        if (!CheckIO((struct IORequest *)&inf->timerIO))
            AbortIO((struct IORequest *)&inf->timerIO);
        WaitIO((struct IORequest *)&inf->timerIO);
        CloseDevice((struct IORequest *)&inf->timerIO);
        if (inf->timerPort.mp_SigBit != SIGB_TIMER_FALLBACK)
            FreeSignal(inf->timerPort.mp_SigBit);
        inf->timerOpen = FALSE;
    }

    D(("_pthread_clear_threadinfo: clearing thread (task value suppressed)\n"));
    memset(inf, 0, sizeof(ThreadInfo));
    NewMinList(&inf->cleanup);
    inf->status = THREAD_STATE_IDLE;
    inf->can_exit = 0;
    D(("_pthread_clear_threadinfo: EXIT\n"));
}

/* If a signal already took the waiter off the list, the condition may already
 * be destroyed (allowed after a broadcast), so it is not touched. */
void
__pthread_cond_unlink(pthread_cond_t *cond, CondWaiter *waiter) {
    if (waiter->signalled)
        return;
    ObtainSemaphore(cond->semaphore);
    if (!waiter->signalled)
        Remove((struct Node *) waiter);
    ReleaseSemaphore(cond->semaphore);
}

int
_pthread_cond_timedwait(pthread_cond_t *cond, pthread_mutex_t *mutex, const struct timespec *abstime, BOOL relative) {
    CondWaiter waiter;
    BYTE signal;
    ULONG sigs = SIGBREAKF_CTRL_C;
    struct Task *task;
    ThreadInfo *inf;
    clock_t clock_type = CLOCK_REALTIME;
    /* The timer request and its reply port live in the ThreadInfo, so a thread
     * without one (anything not started by pthread_create(), such as the
     * threads std::thread creates) polls instead; see the deadline loop below. */
    struct MsgPort *timerPort = NULL;
    struct TimeRequest *timerIO = NULL;
    BOOL useTimerDevice = FALSE;
    struct timespec deadline = { 0, 0 };
    BOOL timedOutByPoll = FALSE;

    if (cond == NULL || mutex == NULL) {
        return EINVAL;
    }

    clock_type = cond->condattr.clock_type;

    /* Check for supported clock type */
    if ((clock_type & ~(CLOCK_MONOTONIC | CLOCK_REALTIME | CLOCK_MONOTONIC_RAW)) != 0) {
        return EINVAL;
    }

    // initialize static conditions
    if (SemaphoreIsInvalid(cond->semaphore))
        _pthread_cond_lazy_init(cond);

    task = FindTask(NULL);
    inf = GetCurrentThreadInfo();

    /* Include the thread's dedicated cancel signal in the wait mask.
     * pthread_cancel() signals that mask to wake the target, but without
     * it here a thread parked in a condition wait (or in sem_wait, which
     * is built on top of this function) never wakes and the cancellation
     * is never acted upon.  The SIGBREAKF_CTRL_C checks below only cover
     * the fallback case where the dedicated signal could not be
     * allocated at thread creation time. */
    if (inf != NULL && inf->cancel_signal_mask != 0)
        sigs |= inf->cancel_signal_mask;

    if (abstime) {
        // Compute relative time BEFORE sending the timer request.
        // This way, if the deadline has already passed we can return
        // ETIMEDOUT immediately without any IO overhead.
        struct timespec rel_time;
        if (!relative) {
            struct timespec starttime;
            // absolute time has to be converted to relative
            // First normalize abstime in case tv_nsec is out of range
            // (e.g. 32-bit overflow from caller's arithmetic)
            struct timespec normabs = *abstime;
            // Use unsigned arithmetic to correctly handle 32-bit signed overflow.
            // When a caller does tv_nsec += ms * 1000000 and the result exceeds
            // INT32_MAX, the signed value wraps negative. Casting to unsigned long
            // recovers the mathematically correct (pre-overflow) value.
            {
                unsigned long uns_nsec = (unsigned long)normabs.tv_nsec;
                normabs.tv_sec += (long)(uns_nsec / 1000000000UL);
                normabs.tv_nsec = (long)(uns_nsec % 1000000000UL);
            }
            clock_gettime(clock_type, &starttime);
            timespec_sub(&rel_time, &normabs, &starttime);
            // Normalize tv_nsec to [0, 999999999] range
            if (rel_time.tv_nsec >= 1000000000L) {
                rel_time.tv_sec += rel_time.tv_nsec / 1000000000L;
                rel_time.tv_nsec = rel_time.tv_nsec % 1000000000L;
            }
            if (rel_time.tv_nsec < 0) {
                rel_time.tv_sec--;
                rel_time.tv_nsec += 1000000000L;
            }
            // Check if the time is already in the past
            if (rel_time.tv_sec < 0 || (rel_time.tv_sec == 0 && rel_time.tv_nsec <= 0)) {
                return ETIMEDOUT;
            }
        } else {
            // relative time - use abstime directly
            // Check if the time is valid
            if (abstime->tv_sec < 0 || (abstime->tv_sec == 0 && abstime->tv_nsec <= 0)) {
                return ETIMEDOUT;
            }
            rel_time = *abstime;
        }

        /* Absolute deadline for the polling path, derived from rel_time so
         * that both the absolute and the relative input forms agree. */
        clock_gettime(clock_type, &deadline);
        deadline.tv_sec += rel_time.tv_sec;
        deadline.tv_nsec += rel_time.tv_nsec;
        if (deadline.tv_nsec >= 1000000000L) {
            deadline.tv_sec++;
            deadline.tv_nsec -= 1000000000L;
        }

        if (inf != NULL) {
            // Lazy-initialize per-thread timer device (opened once, reused across calls)
            timerPort = &inf->timerPort;
            timerIO = &inf->timerIO;
            if (!inf->timerOpen) {
                if (!OpenTimerDevice((struct IORequest *) timerIO, timerPort, task)) {
                    return EINVAL;
                }
                inf->timerOpen = TRUE;
            }
            useTimerDevice = TRUE;

            // prepare the device command and send it
            timerIO->Request.io_Command = TR_ADDREQUEST;
            timerIO->Request.io_Flags = 0;
            TIMESPEC_TO_OLD_TIMEVAL(&timerIO->Time, &rel_time);
            sigs |= (1 << timerPort->mp_SigBit);
            // Clear stale timer signal and drain any leftover messages from previous use
            SetSignal(0, 1 << timerPort->mp_SigBit);
            while (GetMsg(timerPort)) { /* drain */ }
            SendIO((struct IORequest *) timerIO);
        }
    }
    // prepare a waiter node
    waiter.task = task;
    waiter.signalled = FALSE;
    signal = AllocSignal(-1);
    if (signal == -1) {
        signal = SIGB_COND_FALLBACK;
        SetSignal(0, SIGF_COND_FALLBACK);
    }
    waiter.sigbit = signal;
    sigs |= 1 << waiter.sigbit;
    // add it to the end of the list
    ObtainSemaphore(cond->semaphore);
    AddTail((struct List *) cond->waiters, (struct Node *) &waiter);
    ReleaseSemaphore(cond->semaphore);
    // wait for the condition to be signalled or the timeout
    mutex->incond++;
    pthread_mutex_unlock(mutex);

    // Push cancellation cleanup to remove waiter node if thread is cancelled during Wait
    CondWaitCleanup cleanup_ctx;
    cleanup_ctx.cond = cond;
    cleanup_ctx.mutex = mutex;
    cleanup_ctx.waiter = &waiter;
    cleanup_ctx.timerio = useTimerDevice ? (struct IORequest *) timerIO : NULL;
    pthread_cleanup_push(CondWaitCleanupHandler, &cleanup_ctx);

    if (inf != NULL) {
        inf->cond = cond;
        inf->cond_waiter = &waiter;
    }
    __pthread_wait_begin(inf);
    if (abstime && !useTimerDevice) {
        /* No timer request to signal us, so watch the deadline directly.
         * SetSignal() reports what has arrived without blocking, which keeps
         * the condition responsive between polls. */
        ULONG const waitMask = sigs;

        sigs = 0;
        for (;;) {
            struct timespec now;

            sigs = SetSignal(0, waitMask) & waitMask;
            if (sigs != 0)
                break;

            clock_gettime(clock_type, &now);
            if ((now.tv_sec > deadline.tv_sec) ||
                (now.tv_sec == deadline.tv_sec && now.tv_nsec >= deadline.tv_nsec)) {
                timedOutByPoll = TRUE;
                break;
            }

            /* 1 tick granularity, as in _pthread_obtain_sema_timed(). */
            Delay(1);
        }
    } else {
        sigs = Wait(sigs);
    }

    pthread_cleanup_pop(0); // don't execute — we handle cleanup below

    if (__pthread_wait_end(inf))
        __pthread_end_now(inf);
    pthread_mutex_lock(mutex);
    mutex->incond--;
    /* With the mutex held: until then a broadcast can take the waiter off, and
       the condition be destroyed */
    __pthread_cond_unlink(cond, &waiter);
    if (inf != NULL)
        inf->cond_waiter = NULL;

    if (waiter.sigbit != SIGB_COND_FALLBACK)
        FreeSignal(waiter.sigbit);

    if (useTimerDevice) {
        timedOutByPoll = (sigs & (1 << timerPort->mp_SigBit)) != 0;

        // Reset the timer IO for reuse (abort if still pending, then wait for completion)
        if (!CheckIO((struct IORequest *) timerIO))
            AbortIO((struct IORequest *) timerIO);
        WaitIO((struct IORequest *) timerIO);
        /* See comment in _pthread_obtain_sema_timed: prevent double-Remove(). */
        timerIO->Request.io_Flags |= IOF_QUICK;
    }

    /* Another thread ended the process (exit(), _exit() or abort() on a
       pthread, dos.h __exit_requested) and woke the main thread with this
       break: the main thread stops waiting and leaves through its own exit
       path, as pthread_join() does. Posting the break again and returning
       would only have it wake every later wait at once, until a timeout or
       the end of main() let it reach the request. The mutex is let go first,
       so that the exit path's join of the threads does not wait on it. */
    if ((sigs & SIGBREAKF_CTRL_C) && __CLIB4->__exit_requested &&
        (struct Task *) __CLIB4->self == task) {
        __CLIB4->__exit_requested = FALSE;
        pthread_mutex_unlock(mutex);
        _exit(__CLIB4->__exit_value);
    }

    if (abstime) {
        BOOL timedOut = timedOutByPoll;

        /* A signal that took this waiter off the list must not be lost to
           a timeout that arrived at the same time. */
        if (timedOut && !waiter.signalled)
            return ETIMEDOUT;
        else if (sigs & (SIGBREAKF_CTRL_C | (inf != NULL ? inf->cancel_signal_mask : 0))) {
            pthread_testcancel();
            // Re-Enable CTRL-C in case a signal handler is installed
            if (sigs & SIGBREAKF_CTRL_C)
                Signal(task, SIGBREAKF_CTRL_C);
        }
    } else {
        if (sigs & (SIGBREAKF_CTRL_C | (inf != NULL ? inf->cancel_signal_mask : 0))) {
            pthread_testcancel();
            // Re-Enable CTRL-C in case a signal handler is installed
            if (sigs & SIGBREAKF_CTRL_C)
                Signal(task, SIGBREAKF_CTRL_C);
        }
    }

    return 0;
}

int
_pthread_cond_broadcast(pthread_cond_t *cond, BOOL onlyfirst) {
    CondWaiter *waiter;

    if (cond == NULL)
        return EINVAL;

    // initialize static conditions
    if (SemaphoreIsInvalid(cond->semaphore))
        _pthread_cond_lazy_init(cond);

    /* Wake the waiting threads, taking each one off the list. A waiter
       stays on the list until it has the mutex again, so leaving it there
       would send every further signal to the same, already woken waiter
       while the others sleep on: a lost wakeup. */
    ObtainSemaphore(cond->semaphore);
    while ((waiter = (CondWaiter *) RemHead((struct List *) cond->waiters)) != NULL) {
        waiter->signalled = TRUE;
        Signal(waiter->task, 1 << waiter->sigbit);
        if (onlyfirst) break;
    }
    ReleaseSemaphore(cond->semaphore);

    return 0;
}

//
// Constructors, destructors
//
// Store the previous value (before pthread runtime takes over)
static ThreadInfo *old_tls = NULL;

/* poll()/select() (dos.h, __thread_cancel_pending_hook): does the calling
 * thread have a cancellation pending that it would act on? */
static int __pthread_cancel_pending(void) {
    ThreadInfo *inf = GetCurrentThreadInfo();

    return inf != NULL && inf->canceled && inf->cancelstate == PTHREAD_CANCEL_ENABLE;
}

/* errno is per thread (dos.h, __thread_errno_hook): the calling thread's own
 * errno, or NULL for the main thread and tasks this library did not start. */
static int *__pthread_errno_location(void) {
    ThreadInfo *inf = GetCurrentThreadInfo();

    if (inf == NULL || inf == &threads[0])
        return NULL;
    return &inf->errno_value;
}

/* _exit() on a thread other than the main one (struct _clib4's
 * __thread_exit_hook). The main thread is woken with a break, from the
 * task this library recorded for it at its start, so the wake does not
 * depend on the process identity in struct _clib4. The thread then ends as
 * pthread_exit() ends it, so a pthread_join() waiting for it returns. The
 * main thread and a task this library did not create return, and _exit()
 * removes the task as before. */
static void __pthread_exit_from_exit(void) {
    ThreadInfo *inf = GetCurrentThreadInfo();

    if (threads[0].task != NULL)
        Signal((struct Task *) threads[0].task, SIGBREAKF_CTRL_C);
    if (inf == NULL || inf == &threads[0])
        return;
    pthread_exit(NULL);
    __pthread_leave_handler(inf);
}

int __pthread_init_func(void) {
    pthread_t i;
    SHOWMSG("[__pthread_init_func :] Pthread __pthread_init_func called.\n");

    memset(&threads, 0, sizeof(threads));
    NewMinList(&join_list);
    thread_sem = AllocSysObjectTags(ASOT_MUTEX, ASOMUTEX_Recursive, TRUE, TAG_DONE);
    tls_sem = AllocSysObjectTags(ASOT_MUTEX, ASOMUTEX_Recursive, TRUE, TAG_DONE);

    old_tls = get_tls_register();

    // reserve slot 0 for the main thread
    ThreadInfo *inf = &threads[0];

    inf->thread_id = PTHREAD_SLOT_TO_ID(0);
    inf->task = (struct Process *) FindTask(NULL);
    inf->status = THREAD_STATE_RUNNING;
    NewMinList(&inf->cleanup);

    /* The main thread's name starts as its task's name; pthread_setname_np()
     * changes only this copy, never the task's own name. */
    if (inf->task->pr_Task.tc_Node.ln_Name != NULL)
        strncpy(inf->name, inf->task->pr_Task.tc_Node.ln_Name, NAMELEN - 1);

    /* Allocate signals for main thread */
    inf->cancel_signal = AllocSignal(-1);
    if (inf->cancel_signal == -1) {
        inf->cancel_signal_mask = SIGBREAKF_CTRL_C;
    } else {
        inf->cancel_signal_mask = 1L << inf->cancel_signal;
    }

    inf->join_signal = AllocSignal(-1);
    if (inf->join_signal == -1) {
        inf->join_signal_mask = SIGF_PARENT;
    } else {
        inf->join_signal_mask = 1L << inf->join_signal;
    }

    timerMutex = AllocSysObjectTags(ASOT_MUTEX, ASOMUTEX_Recursive, TRUE, TAG_DONE);

    timedTimerPort = AllocSysObjectTags(ASOT_PORT, TAG_DONE);
    timedTimerIO = AllocSysObjectTags(ASOT_IOREQUEST,
                                      ASOIOR_ReplyPort, timedTimerPort,
                                      ASOIOR_Size, sizeof(struct TimeRequest),
                                      TAG_DONE);

    OpenDevice(TIMERNAME, UNIT_WAITUNTIL, (struct IORequest *) timedTimerIO, 0);

    set_tls_register(inf);

    /* Mark all threads as IDLE */
    for (i = PTHREAD_FIRST_THREAD_SLOT; i < PTHREAD_THREADS_MAX; i++) {
        inf = &threads[i];
        inf->status = THREAD_STATE_IDLE;
        inf->cancel_signal = -1; /* No signal allocated yet */
        inf->join_signal = -1;
        inf->join_signal_mask = 0;
        inf->join_thread_id = 0;
    }

    /* _exit() on a thread ends that thread through here (dos.h). */
    __CLIB4->__thread_exit_hook = __pthread_exit_from_exit;
    /* poll() and select() are cancellation points (dos.h). */
    __CLIB4->__thread_cancel_pending_hook = __pthread_cancel_pending;
    __CLIB4->__thread_testcancel_hook = pthread_testcancel;
    /* errno is per thread (dos.h) */
    __CLIB4->__thread_errno_hook = __pthread_errno_location;
    /* The threads' CPU time counts for the program's (dos.h) */
    __CLIB4->__cpu_threads_hook = __pthread_cpu_ticks;
    /* The exit ends the threads when they all wait (dos.h) */
    if (__pthread_library_has_threads())
        __CLIB4->__thread_wait_hook = __pthread_thread_wait;

    return TRUE;
}

/* How long the exit waits for the cancelled threads before it names those still there. */
#define EXIT_REPORT_MS    5000
/* How long they have to end by themselves before those left are ended together:
 * one that sleeps for a moment may still have a device request to finish. */
#define EXIT_GRACE_MS     2000

/* Each thread still there: its slot, its name, and the signals it waits for. */
static void
exit_report_threads(void) {
    pthread_t i;

    for (i = PTHREAD_FIRST_THREAD_SLOT; i < PTHREAD_THREADS_MAX; i++) {
        struct Task *task = (struct Task *) threads[i].task;

        if (task == NULL)
            continue;
        DebugPrintF("[clib4] exit: thread %ld '%s' (task %08lx, %s) has not ended %lu s after the cancel: "
                    "state %lu, waits for %08lx, has %08lx, cancel %08lx\n",
                    (long) PTHREAD_SLOT_TO_ID(i), threads[i].name, (unsigned long) task,
                    threads[i].detached ? "detached" : "joinable",
                    (unsigned long) (EXIT_REPORT_MS / 1000),
                    (unsigned long) task->tc_State, (unsigned long) task->tc_SigWait,
                    (unsigned long) task->tc_SigRecvd, (unsigned long) threads[i].cancel_signal_mask);
    }
}

uint32 __pthread_unparented_pids[PTHREAD_THREADS_MAX];

static struct Process *
pid_hook_function(struct Hook *hook, APTR userdata, struct Process *process) {
    (void) hook;
    return (process->pr_ProcessID == (uint32) userdata) ? process : NULL;
}

static int64
ms_since(const struct timespec *then) {
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64) (now.tv_sec - then->tv_sec) * 1000 + (now.tv_nsec - then->tv_nsec) / 1000000;
}

/* Wait (up to max_ticks) until no process with this id is left; TRUE when
 * it is gone. */
BOOL __pthread_process_gone(uint32 pid, ULONG max_ticks) {
    struct Hook h = {{NULL, NULL}, (HOOKFUNC) pid_hook_function, NULL, NULL};
    ULONG waited = 0;

    while (ProcessScan(&h, (CONST_APTR) pid, 0) != 0) {
        if (waited++ >= max_ticks)
            return FALSE;
        Delay(1);
    }
    return TRUE;
}

void
__pthread_release_stdio(void) {
    struct _clib4 *__clib4 = __CLIB4;
    const struct _glue *g;
    int i;

    for (g = __clib4->__sglue; g != NULL; g = g->next) {
        for (i = 0; i < g->niobs; i++) {
            struct iob *file = g->iobs[i];

            if (file == NULL || !SemaphoreIsMine(file->iob_Lock))
                continue;
            file->iob_TaskLock = NULL;
            CLEAR_FLAG(file->iob_Flags, IOBF_LOCKED);
            while (SemaphoreIsMine(file->iob_Lock))
                ReleaseSemaphore(file->iob_Lock);
        }
    }
    while (SemaphoreIsMine(__clib4->stdio_lock))
        ReleaseSemaphore(__clib4->stdio_lock);
}

/* Between two looks at the threads. Many of them wake once a tick for a short
 * time (in poll() on a pipe, for one). A Delay(1) here could keep in step with
 * them and find them awake each time, so the time differs from look to look. */
static void
exit_pause(void) {
    static const uint8 ms[] = { 7, 16, 11, 19, 5, 13 };
    static uint32 turn = 0;
    ThreadInfo *inf = &threads[0];

    if (!inf->timerOpen)
        inf->timerOpen = OpenTimerDevice((struct IORequest *) &inf->timerIO, &inf->timerPort, FindTask(NULL)) ? TRUE : FALSE;
    if (!inf->timerOpen) {
        Delay(1);
        return;
    }
    inf->timerIO.Request.io_Command = TR_ADDREQUEST;
    inf->timerIO.Request.io_Flags = 0;
    inf->timerIO.Time.Seconds = 0;
    inf->timerIO.Time.Microseconds = ms[turn++ % sizeof(ms)] * 1000;
    SetSignal(0, 1 << inf->timerPort.mp_SigBit);
    SendIO((struct IORequest *) &inf->timerIO);
    WaitIO((struct IORequest *) &inf->timerIO);
    /* See comment in _pthread_obtain_sema_timed: prevent double-Remove(). */
    inf->timerIO.Request.io_Flags |= IOF_QUICK;
}

void __pthread_exit_func(void) {
    pthread_t i;
    ThreadInfo *inf;
    BOOL reported = FALSE;
    struct timespec start;
    struct DOSIFace *IDOS = _IDOS;
    SHOWMSG("[__pthread_exit_func :] Pthread __pthread_exit_func called.\n");
    
    if (IDOS == NULL) {
        SHOWMSG("[__pthread_exit_func :] _IDOS is NULL, skipping cleanup. Most probably called when clib4 version is lower than required.\n");
        return;
    }

    /* A thread that never exits by itself (a daemon-style worker parked in
     * pthread_cond_wait / sem_wait) would wedge the join/wait loop below for
     * ever, making the process unkillable. On POSIX systems exit() simply
     * terminates the remaining threads. Approximate that: request
     * cancellation of every live thread first, so that it ends at its next
     * cancellation point with its cleanup handlers. The threads then have
     * EXIT_GRACE_MS to end, or to finish what they do. Those still there
     * (they wait in a call that is no such point, or have disabled
     * cancellation) end together once they all wait (common.h); one that
     * waits for a CTRL-C in a Wait() of its own is sent it. All leave
     * through the normal pthread exit path, which keeps dos.library's
     * parent/child process accounting intact (no force-removal). */
    __pthread_exit_begins();
    for (i = PTHREAD_FIRST_THREAD_SLOT; i < PTHREAD_THREADS_MAX; i++) {
        inf = &threads[i];
        if (inf->status != THREAD_STATE_IDLE && inf->task != NULL)
            pthread_cancel(PTHREAD_SLOT_TO_ID(i));
    }
    /* By the clock, as a Delay(1) takes far longer than a tick while a thread
     * keeps the processor busy. Every slot is looked at each time: a cleanup
     * handler can start a thread in one that was free. */
    clock_gettime(CLOCK_MONOTONIC, &start);
    while (__pthread_any_left() && ms_since(&start) < EXIT_GRACE_MS)
        Delay(1);

    __pthread_exit_ends = TRUE;
    __sync_synchronize();

    /* A thread that waits outside this library (in a Delay(), a Wait() for
     * other signals or for a semaphore), or that never waits, keeps the wait below
     * going for ever, and the process with all its memory: Odyssey, stopped
     * by a failed allocation, sat there with 2.6 GB. It cannot simply be left
     * behind, as its code is unloaded when this process ends. So that it can
     * at least be told which one it is and what it waits for, the threads
     * still there after EXIT_REPORT_MS are named on the debug output,
     * once, before the wait goes on. */
    while (__pthread_exit_tick()) {
        exit_pause();
        if (!reported && ms_since(&start) >= EXIT_REPORT_MS) {
            reported = TRUE;
            exit_report_threads();
        }
    }

    // if we don't do this we can easily end up with unloaded code being executed
    for (i = PTHREAD_FIRST_THREAD_SLOT; i < PTHREAD_THREADS_MAX; i++) {
        inf = &threads[i];
        if (inf->detached) {
            // TODO longer delay between retries?
            while (inf->task)
                Delay(1);
        } else {
            /* Join any non-idle joinable thread, not just RUNNING.
             * Threads in JOINING/WAITING/TERMINATING states also need cleanup. */
            if (inf->status != THREAD_STATE_IDLE)
                pthread_join(PTHREAD_SLOT_TO_ID(i), NULL);
        }
    }

    /* A thread started by another thread is no DOS child of this process,
     * so DOS does not hold back this exit (and the unloading of the code the
     * thread still runs on its way out) until its process is gone. Wait for
     * that here. */
    for (i = PTHREAD_FIRST_THREAD_SLOT; i < PTHREAD_THREADS_MAX; i++) {
        if (__pthread_unparented_pids[i] != 0) {
            __pthread_process_gone(__pthread_unparented_pids[i], 10 * TICKS_PER_SECOND);
            __pthread_unparented_pids[i] = 0;
        }
    }

    __pthread_exit_over();
    if (__pthread_library_has_threads()) {
        __CLIB4->__thread_wait_hook = NULL;
    }

	MutexObtain(thread_sem);
	inf = &threads[0];

	/* Close per-thread timer device for main thread if it was lazily opened */
	if (inf->timerOpen) {
		if (!CheckIO((struct IORequest *)&inf->timerIO))
			AbortIO((struct IORequest *)&inf->timerIO);
		WaitIO((struct IORequest *)&inf->timerIO);
		CloseDevice((struct IORequest *)&inf->timerIO);
		if (inf->timerPort.mp_SigBit != SIGB_TIMER_FALLBACK)
			FreeSignal(inf->timerPort.mp_SigBit);
		inf->timerOpen = FALSE;
	}

	if (inf->cancel_signal != -1) {
		D(("_pthread_clear_threadinfo: Freeing cancel signal %d\n", inf->cancel_signal));
		FreeSignal(inf->cancel_signal);
		inf->cancel_signal = -1;
	}
	if (inf->join_signal != -1) {
		D(("_pthread_clear_threadinfo: Freeing join signal %d\n", inf->join_signal));
		FreeSignal(inf->join_signal);
		inf->join_signal = -1;
	}
	MutexRelease(thread_sem);

    if (thread_sem) {
        FreeSysObject(ASOT_MUTEX, thread_sem);
        thread_sem = NULL;
    }
    if (tls_sem) {
        FreeSysObject(ASOT_MUTEX, tls_sem);
        tls_sem = NULL;
    }
    if (timerMutex) {
        FreeSysObject(ASOT_MUTEX, timerMutex);
        timerMutex = NULL;
    }
    if (timedTimerIO) {
        CloseDevice((struct IORequest *) timedTimerIO);
        FreeSysObject(ASOT_IOREQUEST, timedTimerIO);
        timedTimerIO = NULL;
    }
    if (timedTimerPort) {
        FreeSysObject(ASOT_PORT, timedTimerPort);
        timedTimerPort = NULL;
    }

    /* No thread left: errno is the process's again */
    __CLIB4->__thread_errno_hook = NULL;
    __CLIB4->__cpu_threads_hook = NULL;

    set_tls_register(NULL);
}


void __pthread_init(void) {
    ENTER();
    SHOWMSG("[__pthread_init :] Pthread constructor called.\n");
    _DOSBase = OpenLibrary("dos.library", MIN_OS_VERSION);
    if (_DOSBase) {
        _IDOS = (struct DOSIFace *) GetInterface((struct Library *) _DOSBase, "main", 1, NULL);
        if (!_IDOS) {
            CloseLibrary(_DOSBase);
            _DOSBase = NULL;
        }
        else
            __pthread_init_func();
    }
    LEAVE();
}

void __pthread_exit(void) {
    ENTER();
    SHOWMSG("[__pthread_exit :] Pthread destructor called.\n");

    __pthread_exit_func();

    if (_IDOS != NULL) {
        DropInterface((struct Interface *) _IDOS);
        _IDOS = NULL;
    }

    if (_DOSBase != NULL) {
        CloseLibrary(_DOSBase);
        _DOSBase = NULL;
    }

    LEAVE();
}
