/*
 * $Id: time_cpu_clock.c,v 1.0 2026-12-21 12:00:00 clib4devs Exp $
*/

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#include <exec/execbase.h>

#include "debug/sampler.h"

/*
 * CPU time of the tasks of a program: clock(), times(), getrusage(),
 * CLOCK_PROCESS_CPUTIME_ID and CLOCK_THREAD_CPUTIME_ID.
 *
 * AmigaOS keeps no CPU time per task that a program can read, but exec calls
 * a task's tc_Launch function each time the task gets the CPU and its
 * tc_Switch function each time it loses it, when TF_LAUNCH and TF_SWITCH are
 * set in tc_Flags. With them each task of the program (the main task and
 * every pthread) adds up its own time slices in a struct __cpu_clock, read
 * from the CPU's time base register.
 *
 * Each record is written only by its own task's hooks, which exec runs with
 * task switching off, and by the task itself when it stops counting.
 * Another task reading a record can only see it change if it was switched
 * out while it read, and then the record's switch count has changed too: it
 * reads again.
 *
 * The hooks get no arguments and may not call any library function: they
 * find the task in ExecBase->ThisTask, the program through pr_UID (set by
 * libOpen()), and the record in the program (the main task's) or through the
 * task's tc_UserData (a pthread's, see libpthread's ThreadInfo).
 *
 * The hooks are only set if the task has none (a debugger or profiler may
 * use them); such a task is not counted, and the CPU time falls back to the
 * time since the program started, as it was before.
 */

/* Time base ticks per second, 0 until the first count starts */
static uint64 timebase_hz;

#if !defined(__arm__) && !defined(__aarch64__)
/* TRUE on an e500, which has no mftb instruction: there the time base is read
 * with mfspr. Set before the first read. */
static BOOL timebase_spr;
#endif

static inline uint64
read_timebase(void) {
#if defined(__arm__) || defined(__aarch64__)
    /* Not reached: on ARM __cpu_clock_start() counts no task. */
    return 0;
#else
    uint32 hi, lo, hi2;

    if (timebase_spr) {
        do {
            __asm__ volatile ("mfspr %0,269" : "=r" (hi));
            __asm__ volatile ("mfspr %0,268" : "=r" (lo));
            __asm__ volatile ("mfspr %0,269" : "=r" (hi2));
        } while (hi != hi2);

        return ((uint64) hi << 32) | lo;
    }

    do {
        __asm__ volatile ("mftbu %0" : "=r" (hi));
        __asm__ volatile ("mftb %0" : "=r" (lo));
        __asm__ volatile ("mftbu %0" : "=r" (hi2));
    } while (hi != hi2);

    return ((uint64) hi << 32) | lo;
#endif
}

/* The record of TASK, a task with the hooks set. */
static inline struct __cpu_clock *
record_of(struct Task *task) {
    struct _clib4 *__clib4 = (struct _clib4 *) ((struct Process *) task)->pr_UID;

    if (__clib4 == NULL)
        return NULL;
    if (task == (struct Task *) __clib4->self)
        return &__clib4->__cpu_main;
    return (struct __cpu_clock *) task->tc_UserData;
}

static void
cpu_clock_launch(void) {
    struct __cpu_clock *cc = record_of(((struct ExecBase *) IExec->Data.LibBase)->ThisTask);

    if (cc != NULL)
        cc->launched = read_timebase();
}

static void
cpu_clock_switch(void) {
    struct __cpu_clock *cc = record_of(((struct ExecBase *) IExec->Data.LibBase)->ThisTask);

    if (cc != NULL) {
        cc->total += read_timebase() - cc->launched;
        cc->switches++;
    }
}

/*
 * Starts counting the CPU time of the calling task in CC: the main task's
 * record in the program, or a pthread's, which its tc_UserData points to.
 * Returns FALSE, and the task is not counted, if its hooks are in use.
 */
BOOL
__cpu_clock_start(struct __cpu_clock *cc) {
    struct Task *task = FindTask(NULL);
    struct _clib4 *__clib4 = (struct _clib4 *) ((struct Process *) task)->pr_UID;

    cc->total = 0;
    cc->switches = 0;
    cc->counting = FALSE;

#if defined(__arm__) || defined(__aarch64__)
    /* The ARM exec does not call tc_Launch and tc_Switch: CPU time stays the time since
       the program started. */
    (void) __clib4;
    return FALSE;
#endif

#if !defined(__arm__) && !defined(__aarch64__)
    if (timebase_hz == 0) {
        uint32 family = CPUFAMILY_UNKNOWN;

        /* The way to read comes first: another task that finds the speed set
           reads at once. */
        GetCPUInfoTags(GCIT_Family, &family, TAG_DONE);
        timebase_spr = family == CPUFAMILY_E500;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        GetCPUInfoTags(GCIT_TimeBaseSpeed, &timebase_hz, TAG_DONE);
    }
#endif

    if (timebase_hz == 0 || __clib4 == NULL || task->tc_Node.ln_Type != NT_PROCESS)
        return FALSE;
    /* The hooks have to find this record */
    if (cc != (task == (struct Task *) __clib4->self ? &__clib4->__cpu_main : (struct __cpu_clock *) task->tc_UserData))
        return FALSE;
    if (task->tc_Launch != NULL || task->tc_Switch != NULL || (task->tc_Flags & (TF_LAUNCH | TF_SWITCH)) != 0)
        return FALSE;

    task->tc_Launch = (APTR) cpu_clock_launch;
    task->tc_Switch = (APTR) cpu_clock_switch;
    cc->launched = read_timebase();
    cc->counting = TRUE;
    /* Exec may change other flags of a task: set these two atomically */
    __atomic_fetch_or(&task->tc_Flags, TF_LAUNCH | TF_SWITCH, __ATOMIC_SEQ_CST);
    __sampler_add(__clib4, task, cc);

    return TRUE;
}

/*
 * Stops counting the calling task's CPU time, which then stays in CC. It has
 * to happen before the record or the program state the hooks use (pr_UID)
 * goes away.
 */
void
__cpu_clock_stop(struct __cpu_clock *cc) {
    struct Task *task = FindTask(NULL);

    if (!cc->counting)
        return;

    __atomic_fetch_and(&task->tc_Flags, (uint8) ~(TF_LAUNCH | TF_SWITCH), __ATOMIC_SEQ_CST);
    task->tc_Launch = NULL;
    task->tc_Switch = NULL;

    /* The slice the task is running in, which no switch has counted */
    cc->total += read_timebase() - cc->launched;
    cc->switches++;
    cc->counting = FALSE;

    /* A thread that opened and closed the library itself has no program
       state left here. */
    if (((struct Process *) task)->pr_UID != 0)
        __sampler_remove((struct _clib4 *) ((struct Process *) task)->pr_UID, task);
}

/* The calling task's record, if it is counted. */
static struct __cpu_clock *
own_record(struct _clib4 *__clib4) {
    struct Task *task = FindTask(NULL);
    struct __cpu_clock *cc;

    if (task->tc_Switch != (APTR) cpu_clock_switch)
        return NULL;
    cc = task == (struct Task *) __clib4->self ? &__clib4->__cpu_main : (struct __cpu_clock *) task->tc_UserData;
    return cc->counting ? cc : NULL;
}

static void
ticks_to_timespec(uint64 ticks, struct timespec *ts) {
    ts->tv_sec = (time_t) (ticks / timebase_hz);
    ts->tv_nsec = (long) ((ticks % timebase_hz) * 1000000000ULL / timebase_hz);
}

/*
 * The CPU time of the program (all its tasks: the main task, its threads
 * running and ended) or, with THREAD, of the calling task. Without counts
 * (the main task's hooks were in use, or the calling task is not counted),
 * the time since the program started, as clib4 gave before.
 */
void
__cpu_time(struct _clib4 *__clib4, BOOL thread, struct timespec *ts) {
    struct __cpu_clock *own = own_record(__clib4);
    uint64 ticks;
    uint32 switches;

    if (own == NULL || (!thread && !__clib4->__cpu_main.counting)) {
        struct timeval now;
        long sec, usec;

        DECLARE_TIMERBASE_R(__clib4);
        GetSysTime((struct TimeVal *) &now);
        sec = now.tv_sec - __clib4->clock.tv_sec;
        usec = now.tv_usec - __clib4->clock.tv_usec;
        if (usec < 0) {
            usec += 1000000;
            sec--;
        }
        ts->tv_sec = sec;
        ts->tv_nsec = usec * 1000;
        return;
    }

    /* Counted so far, and the slice running now: again if a switch came between */
    do {
        switches = own->switches;
        if (thread)
            ticks = own->total;
        else {
            ticks = own == &__clib4->__cpu_main ? own->total : __cpu_clock_ticks(&__clib4->__cpu_main);
            if (__clib4->__cpu_threads_hook != NULL)
                ticks += __clib4->__cpu_threads_hook();
        }
        ticks += read_timebase() - own->launched;
    } while (switches != own->switches);

    ticks_to_timespec(ticks, ts);
}

/* The resolution of the CPU-time clocks */
void
__cpu_time_resolution(struct timespec *ts) {
    if (timebase_hz == 0)
        GetCPUInfoTags(GCIT_TimeBaseSpeed, &timebase_hz, TAG_DONE);

    ts->tv_sec = 0;
    ts->tv_nsec = timebase_hz != 0 ? (long) ((1000000000ULL + timebase_hz - 1) / timebase_hz) : 1000;
}
