/*
 * The lock order checker of this library: what the mutex and read-write lock
 * functions tell it, and how its reports get out. The checker itself is in
 * lock_order.c; README.md describes it.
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

#include <execinfo.h>

#include "common.h"
#include "pthread.h"

int __pthread_lock_check = 0;

/* About 2.3 MB, allocated only if the checker is on */
static const struct lo_limits limits = { .locks = 4096, .holds = 2048, .edges = 8192, .reports = 50, .search = 20000 };

static struct lock_order *order;
/*
 * Guards order. Nothing is called with it held, so it cannot be part of a
 * deadlock: stacks are walked before, and reports are written after.
 */
static APTR order_mutex;
/* One report at a time is written. Two threads that look up symbols at once crash in elf.library. */
static APTR output_mutex;

#define REPORT_SIZE 16384

struct text {
    char *buffer;
    size_t used;
};

void
__lock_check_init(void) {
    struct DOSIFace *IDOS = _IDOS;
    char value[8];
    void *memory;

    if (GetVar("CLIB4_LOCK_CHECK", value, sizeof(value), 0) <= 0 || (value[0] != '1' && value[0] != '2'))
        return;
    memory = calloc(1, __lock_order_size(&limits));
    order_mutex = AllocSysObjectTags(ASOT_MUTEX, TAG_DONE);
    output_mutex = AllocSysObjectTags(ASOT_MUTEX, TAG_DONE);
    if (memory == NULL || order_mutex == NULL || output_mutex == NULL) {
        DebugPrintF("[clib4] lock check: no memory, it stays off\n");
        if (order_mutex != NULL)
            FreeSysObject(ASOT_MUTEX, order_mutex);
        if (output_mutex != NULL)
            FreeSysObject(ASOT_MUTEX, output_mutex);
        free(memory);
        return;
    }
    order = __lock_order_init(memory, &limits);
    __pthread_lock_check = value[0] - '0';
}

/* No other thread is left. */
void
__lock_check_exit(void) {
    if (order == NULL)
        return;
    __pthread_lock_check = 0;
    FreeSysObject(ASOT_MUTEX, order_mutex);
    FreeSysObject(ASOT_MUTEX, output_mutex);
    free(order);
    order = NULL;
}

/* ---- output ---- */

static void
flush_text(struct text *t) {
    if (t->used != 0)
        write(STDERR_FILENO, t->buffer, t->used);
    t->used = 0;
}

/* A report goes to stderr in one piece, not through stdio: the thread may hold a
 * lock that the one which has locked stderr waits for. */
static void
put_text(void *context, const char *line) {
    struct text *t = context;
    const size_t length = strlen(line);

    DebugPrintF("%s", line);
    if (t->buffer == NULL) {
        write(STDERR_FILENO, line, length);
        return;
    }
    if (t->used + length > REPORT_SIZE)
        flush_text(t);
    memcpy(t->buffer + t->used, line, length);
    t->used += length;
}

static void
put_symbol(void *context, void *address, char *buffer, size_t size) {
    char **symbols = backtrace_symbols(&address, 1);

    (void) context;
    if (symbols != NULL && symbols[0] != NULL)
        snprintf(buffer, size, "%s", symbols[0]);
    else
        snprintf(buffer, size, "%p", address);
    if (symbols != NULL)
        free(symbols[0]);
    free(symbols);
}

/* Leaves order_mutex and writes what there is to report. */
static void
leave(void) {
    const struct lo_report *report = __lock_order_next(order);
    const int saved_errno = errno;
    BOOL stop = FALSE;

    MutexRelease(order_mutex);
    if (report == NULL)
        return;
    while (report != NULL) {
        struct text t = { malloc(REPORT_SIZE), 0 };
        const struct lo_output out = { put_text, put_symbol, &t };

        MutexObtain(output_mutex);
        __lock_order_print(report, &out);
        flush_text(&t);
        MutexRelease(output_mutex);
        free(t.buffer);
        if (report->kind < LO_FULL_LOCKS && __pthread_lock_check == 2)
            stop = TRUE;
        MutexObtain(order_mutex);
        report = __lock_order_next(order);
        MutexRelease(order_mutex);
    }
    if (stop) {
        __pthread_lock_check = 0;
        abort();
    }
    errno = saved_errno;
}

/* ---- what the lock functions call ---- */

/* The stack from the caller of the pthread function on. Returns the thread's identity. */
static uintptr_t
enter(struct lo_place *at, void *caller) {
    const struct Task *task = FindTask(NULL);
    const ThreadInfo *inf = GetCurrentThreadInfo();
    const char *name = inf != NULL && inf->name[0] != '\0' ? inf->name : task->tc_Node.ln_Name;
    void *stack[LO_STACK + 8] = { NULL };
    int depth, i;

    memset(at, 0, sizeof(*at));
    at->thread = inf != NULL ? (unsigned) PTHREAD_SLOT_TO_ID(inf - threads) : 0;
    if (name != NULL)
        strncpy(at->name, name, sizeof(at->name) - 1);

    /* The first ones are of this file and the pthread function. */
    depth = backtrace(stack, LO_STACK + 8);
    for (i = 0; i < depth && stack[i] != caller; i++)
        ;
    at->stack[at->depth++] = caller;
    for (i++; i < depth && at->depth < LO_STACK; i++)
        if (stack[i] != NULL)
            at->stack[at->depth++] = stack[i];

    MutexObtain(order_mutex);
    return (uintptr_t) task;
}

void
__lock_check_taken(const void *lock, unsigned flags, void *caller) {
    struct lo_place at;
    uintptr_t thread = enter(&at, caller);

    __lock_order_taken(order, thread, &at, (uintptr_t) lock, flags);
    leave();
}

void
__lock_check_released(const void *lock, unsigned flags, void *caller) {
    struct lo_place at;
    uintptr_t thread = enter(&at, caller);

    __lock_order_released(order, thread, &at, (uintptr_t) lock, flags);
    leave();
}

void
__lock_check_destroy(const void *lock, void *caller) {
    struct lo_place at;

    enter(&at, caller);
    __lock_order_destroy(order, &at, (uintptr_t) lock);
    leave();
}

void
__lock_check_forget(const void *lock) {
    MutexObtain(order_mutex);
    __lock_order_forget(order, (uintptr_t) lock);
    MutexRelease(order_mutex);
}

/* exit() ends the threads wherever they are: what they hold then says nothing. */
void
__lock_check_thread_end(const ThreadInfo *inf) {
    MutexObtain(order_mutex);
    __lock_order_thread_end(order, (uintptr_t) inf->task, inf->runs_nothing || __pthread_exit_runs);
    leave();
}
