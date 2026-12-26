/*
  $Id: common.c,v 1.00 2022-07-18 12:09:49 clib4devs Exp $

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

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#include "common.h"
#include "pthread.h"
#include "../shared_library/interface.h"

extern struct Interface *IClib4;      /* clib4.library's main interface, as the stubs use it */

#if !defined(__arm__) && !defined(__aarch64__)
register ThreadInfo * __tls_reg asm(TLS_REGISTER);
#endif

//
// Helper functions
//
int SemaphoreIsInvalid(struct SignalSemaphore *sem) {
    return (!sem || sem->ss_Link.ln_Type != NT_SIGNALSEM || sem->ss_WaitQueue.mlh_Tail != NULL);
}

int SemaphoreIsMine(struct SignalSemaphore *sem) {
    struct Task *me = FindTask(NULL);
    return (sem && sem->ss_NestCount > 0 && sem->ss_Owner == me);
}

int MutexIsMine(pthread_mutex_t *mutex) {
    struct Task *me = FindTask(NULL);
    return (mutex && mutex->owner == me);
}

void MutexTaken(pthread_mutex_t *mutex, int wasMine) {
    if (wasMine && MUTEX_KIND(mutex) == PTHREAD_MUTEX_RECURSIVE)
        mutex->kind += MUTEX_NEST_ONE;
    else
        mutex->owner = FindTask(NULL);
}

volatile BOOL __pthread_exit_ends = FALSE;
/* All the threads waited at once: they all end now. */
static volatile BOOL exit_all_waited = FALSE;
/* The main thread is in __pthread_exit_func() */
volatile BOOL __pthread_exit_runs = FALSE;

/* Counts the waits that are over: did a thread run while the others were looked at? */
static volatile uint32 exit_waits_over = 0;

BOOL __pthread_library_is(UWORD version, UWORD revision) {
    const struct Library *lib = IClib4 != NULL ? (const struct Library *) IClib4->Data.LibBase : NULL;

    return (BOOL) (lib != NULL && (lib->lib_Version > version ||
                                   (lib->lib_Version == version && lib->lib_Revision >= revision)));
}

static BOOL is_ending(const ThreadInfo *inf) {
    return (BOOL) (inf->status == THREAD_STATE_TERMINATING || inf->status == THREAD_STATE_DESTRUCT);
}

/* Is it a thread, not the main one, that is not ending yet? */
static BOOL is_left(const ThreadInfo *inf) {
    return (BOOL) (inf != NULL && inf != &threads[0] && !is_ending(inf));
}

void __pthread_wait_begin(ThreadInfo *inf) {
    if (is_left(inf))
        inf->waiting = TRUE;
}

BOOL __pthread_wait_over(void) {
    return exit_all_waited;
}

BOOL __pthread_wait_end(ThreadInfo *inf) {
    BOOL end;

    if (!is_left(inf))
        return FALSE;
    inf->waiting = FALSE;
    /* Also a memory barrier: the main thread sets the flag before it looks at
     * the threads, so one of the two sees what the other one wrote */
    __sync_fetch_and_add(&exit_waits_over, 1);
    if (!__pthread_exit_ends)
        return FALSE;
    MutexObtain(thread_sem);
    end = exit_all_waited;
    MutexRelease(thread_sem);
    return end;
}

void __pthread_end_now(ThreadInfo *inf) {
    SetSignal(0, SIGBREAKF_CTRL_C | inf->cancel_signal_mask);
    /* In a condition wait: the node on the condition's list is on this stack */
    if (inf->cond_waiter != NULL)
        __pthread_cond_unlink(inf->cond, inf->cond_waiter);
    inf->runs_nothing = TRUE;
    pthread_exit(PTHREAD_CANCELED);
}

/* The threads that are left, and whether each of them waits: one that is marked
 * but could run has been woken, or does not wait yet. Under thread_sem. */
#define THREADS_WAIT  0
#define THREADS_READY 1     /* no, but all are marked */
#define THREADS_RUN   2
static int look_at_threads(int *left) {
    int i, state = THREADS_WAIT;

    *left = 0;
    for (i = PTHREAD_FIRST_THREAD_SLOT; i < PTHREAD_THREADS_MAX; i++) {
        const struct Task *task = (const struct Task *) threads[i].task;

        if (task == NULL || threads[i].status == THREAD_STATE_IDLE)
            continue;
        (*left)++;
        if (!threads[i].waiting || is_ending(&threads[i]))
            state = THREADS_RUN;
        else if (task->tc_State != TS_WAIT && state == THREADS_WAIT)
            state = THREADS_READY;
    }
    return state;
}

/* Does it wait for a CTRL-C in a Wait() of the program's own? The waits of this
 * library are marked, except those of a thread that is ending, and a few that
 * a CTRL-C may end too, such as readv() on a socket. clib4.library marks its
 * own from WAIT_HOOK_VERSION on. */
static BOOL waits_for_break(const ThreadInfo *inf) {
    const struct Task *task = (const struct Task *) inf->task;

    if (!__pthread_library_is(WAIT_HOOK_VERSION, WAIT_HOOK_REVISION))
        return FALSE;
    if (is_ending(inf) || task->tc_State != TS_WAIT || (task->tc_SigWait & SIGBREAKF_CTRL_C) == 0)
        return FALSE;
    /* Looked at last: a wait of this library is marked before it begins */
    __sync_synchronize();
    return (BOOL) !inf->waiting;
}

BOOL __pthread_any_left(void) {
    int left;

    MutexObtain(thread_sem);
    look_at_threads(&left);
    MutexRelease(thread_sem);
    return (BOOL) (left != 0);
}

BOOL __pthread_exit_tick(void) {
    int i, left, state, tries;
    uint32 waits_over;

    for (tries = 0; tries < 10; tries++) {
        MutexObtain(thread_sem);
        waits_over = __sync_fetch_and_add(&exit_waits_over, 0);
        state = look_at_threads(&left);
        /* One in a Wait() of the program's own does not see the cancel. If it
         * waits for a CTRL-C, that is how it is asked to end. */
        for (i = PTHREAD_FIRST_THREAD_SLOT; state == THREADS_RUN && i < PTHREAD_THREADS_MAX; i++) {
            if (threads[i].task != NULL && threads[i].status != THREAD_STATE_IDLE && waits_for_break(&threads[i]))
                Signal((struct Task *) threads[i].task, SIGBREAKF_CTRL_C);
        }
        /* They are looked at one after the other, and can wake each other
         * meanwhile. If all of them wait the second time too, and no wait was
         * over in between, there was a moment at which all of them waited. */
        if (state == THREADS_WAIT && left != 0 && !exit_all_waited &&
            (state = look_at_threads(&left)) == THREADS_WAIT &&
            __sync_fetch_and_add(&exit_waits_over, 0) == waits_over) {
            exit_all_waited = TRUE;
            for (i = PTHREAD_FIRST_THREAD_SLOT; i < PTHREAD_THREADS_MAX; i++) {
                if (threads[i].task != NULL && threads[i].status != THREAD_STATE_IDLE)
                    Signal((struct Task *) threads[i].task, SIGBREAKF_CTRL_C | threads[i].cancel_signal_mask);
            }
        }
        MutexRelease(thread_sem);
        if (state != THREADS_READY || exit_all_waited)
            break;
        /* Those that wait a tick at a time wake with this thread: let them
         * run first, or they would be found ready every time */
        sched_yield();
    }
    return (BOOL) (left != 0);
}

void __pthread_leave_handler(ThreadInfo *inf) {
    if (inf == NULL || inf == &threads[0] || inf->status != THREAD_STATE_TERMINATING)
        return;
    inf->runs_nothing = TRUE;
    __pthread_release_stdio();
    longjmp(inf->jmp, 1);
}

void __pthread_exit_begins(void) {
    __pthread_exit_runs = TRUE;
}

void __pthread_exit_over(void) {
    __pthread_exit_runs = __pthread_exit_ends = exit_all_waited = FALSE;
}

/* struct _clib4's __thread_wait_hook (THREAD_* in stdlib_protos.h) */
int __pthread_thread_wait(int op) {
    const ThreadInfo *data = (const ThreadInfo *) FindTask(NULL)->tc_UserData, *tls = get_tls_register();
    ThreadInfo *inf;

    /* Not a thread of this library: known without a search through all slots,
     * as this is called for every wait */
    if ((data < &threads[0] || data >= &threads[PTHREAD_THREADS_MAX]) &&
        (tls < &threads[0] || tls >= &threads[PTHREAD_THREADS_MAX]))
        return FALSE;
    inf = GetCurrentThreadInfo();
    if (op == THREAD_EXITS) {
        /* With its cleanup handlers, which may release what others wait for */
        if (__pthread_exit_runs && inf != NULL && inf != &threads[0]) {
            pthread_exit(PTHREAD_CANCELED);
            __pthread_leave_handler(inf);
        }
        return FALSE;
    }
    if (op == THREAD_CANCELLED)
        return inf != NULL && inf->canceled &&
               (inf->cancel_signal_mask & __CLIB4->_interrupting_alarm_signal) != 0;
    if (!is_left(inf))
        return FALSE;
    switch (op) {
        case THREAD_WAITS:
            __pthread_wait_begin(inf);
            break;
        case THREAD_WAITED:
            return __pthread_wait_end(inf);
        case THREAD_ENDS:
            __pthread_end_now(inf);
            break;
        case THREAD_LEFT:
            return __pthread_exit_ends;
        default:
            break;
    }
    return FALSE;
}

ThreadInfo *GetThreadInfo(pthread_t thread) {
    // TODO: more robust error handling?
    if (thread >= PTHREAD_SLOT_TO_ID(0) && thread <= PTHREAD_SLOT_TO_ID(PTHREAD_THREADS_MAX - 1))
        return &threads[thread - PTHREAD_SLOT_TO_ID(0)];

    return NULL;
}

#if defined(__arm__) || defined(__aarch64__)
/* r2 carries arguments on ARM, so no register is free for this. A thread starts with its
 * ThreadInfo as the task's user data; GetCurrentThreadInfo checks what it reads, since a
 * program may use that field too. */
void set_tls_register(ThreadInfo *ti) {
    (void) ti;
}

ThreadInfo *get_tls_register(void) {
    return (ThreadInfo *) FindTask(NULL)->tc_UserData;
}
#else
void set_tls_register(ThreadInfo *ti) {
    __tls_reg = ti;
}

ThreadInfo *get_tls_register(void) {
    return __tls_reg;
}
#endif

ThreadInfo *GetCurrentThreadInfo() {
    ThreadInfo *inf = get_tls_register();
    struct Task *task = FindTask(NULL);

    /* Validate: the TLS register (r2) must point inside the threads array
     * AND the stored task pointer must match the calling task.
     * On the main thread, register r2 may be clobbered by the ABI (TOC
     * pointer) so it can contain a non-NULL but invalid pointer.
     * Even when r2 looks valid, it may reference a different thread's
     * ThreadInfo if r2 was clobbered to a value that happens to fall
     * inside the array.  The task check catches this case. */
    if (inf >= &threads[0] && inf < &threads[PTHREAD_THREADS_MAX]
        && (struct Task *)inf->task == task) {
        return inf;
    }

    /* Fallback: look up by task pointer.
     * This handles the main thread case where r2 is not set or has been
     * overwritten by the compiler/system, and any case where the fast
     * path validation failed above. */
    for (int i = 0; i < PTHREAD_THREADS_MAX; i++) {
        if ((struct Task *)threads[i].task == task && threads[i].status != THREAD_STATE_IDLE) {
            return &threads[i];
        }
    }

    return NULL;
}

/* The slot in threads[] of task, or PTHREAD_THREADS_MAX if it has none. */
pthread_t GetThreadSlot(struct Task *task) {
    pthread_t i;

    /* When searching for an empty slot (task==NULL), start from
     * PTHREAD_FIRST_THREAD_SLOT to preserve slot 0 for the main thread.
     * When searching for a specific task, start from 0 so that the main
     * thread stored in threads[0] can also be found (e.g. pthread_self()
     * called from main). */
    pthread_t start = (task == NULL) ? PTHREAD_FIRST_THREAD_SLOT : 0;

    for (i = start; i < PTHREAD_THREADS_MAX; i++) {
        if (threads[i].task == (struct Process *) task) {
            /* When searching for an empty slot (task==NULL), also require IDLE status
             * to skip slots that are being set up by another concurrent pthread_create */
            if (task == NULL && threads[i].status != THREAD_STATE_IDLE)
                continue;
            break;
        }
    }

    return i;
}

BOOL
OpenTimerDevice(struct IORequest *io, struct MsgPort *mp, struct Task *task) {
    BYTE signal;

    // prepare MsgPort
    mp->mp_Node.ln_Type = NT_MSGPORT;
    mp->mp_Node.ln_Pri = 0;
    mp->mp_Node.ln_Name = NULL;
    mp->mp_Flags = PA_SIGNAL;
    mp->mp_SigTask = task;
    signal = AllocSignal(-1);
    if (signal == -1) {
        signal = SIGB_TIMER_FALLBACK;
        SetSignal(0, SIGF_TIMER_FALLBACK);
    }
    mp->mp_SigBit = signal;
    NewList(&mp->mp_MsgList);

    // prepare IORequest
    io->io_Message.mn_Node.ln_Type = NT_MESSAGE;
    io->io_Message.mn_Node.ln_Pri = 0;
    io->io_Message.mn_Node.ln_Name = NULL;
    io->io_Message.mn_ReplyPort = mp;
    io->io_Message.mn_Length = sizeof(struct TimeRequest);

    // open timer.device
    return !OpenDevice((STRPTR) TIMERNAME, UNIT_MICROHZ, io, 0);
}

void
CloseTimerDevice(struct IORequest *io) {
    struct MsgPort *mp;

    if (!CheckIO(io)) {
        AbortIO(io);
    }
    WaitIO(io);

    if (io->io_Device != NULL)
        CloseDevice(io);

    mp = io->io_Message.mn_ReplyPort;
    if (mp->mp_SigBit != SIGB_TIMER_FALLBACK)
        FreeSignal(mp->mp_SigBit);
}