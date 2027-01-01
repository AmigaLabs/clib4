/*
 * $Id: debug_sampler.c,v 1.0 2026-12-31 00:00:00 clib4devs Exp $
 *
 * CLIB4_PROFILE=<file>: where a program spends its CPU time, without building it anew.
 *
 * A process of its own wakes up CLIB4_PROFILE_RATE times a second (250 if it is not set). It looks at the CPU time of
 * each task of the program, which cpu_clock.c counts, and if there is more than the last time, notes the calls on that
 * task's stack with the difference as their weight, in microseconds. So it is CPU time that is shown, not time that
 * passes, and a wake up that comes late loses nothing of it. At the end of the program it is written to the file, a line
 * for each stack, as flame graph tools read it.
 *
 * The names of functions come from the system's debug symbols: a stripped program shows its name and an offset.
 */

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#include <dos/dostags.h>
#include <exec/interrupts.h>
#include <proto/dos.h>
#include <proto/timer.h>

#include "sample_table.h"
#include "sampler.h"

#define RATE      250
#define MAX_RATE  2000
#define MAX_TASKS 256
#define NAMES     4096 /* buckets */

struct watched {
    struct Task *task;
    const struct __cpu_clock *cc;
    uint64 seen;
    const char *name;
};

struct name {
    struct name *next;
    const void *address; /* NULL: this is a text */
    const char *text;
    char buffer[];
};

struct sampler {
    struct sample_table table;
    struct _clib4 *clib4;
    struct Process *process;
    struct Task *parent;
    BYTE signal;
    volatile BOOL stop, ready;
    ULONG rate;
    uint64 timebase;
    struct watched tasks[MAX_TASKS]; /* under Forbid() */
    struct name *names[NAMES];
    struct DebugIFace *IDebug;
    BPTR out;
    char buffer[4096];
    size_t used;
    ULONG unwatched;
    uint64 ended; /* ticks of threads that ended, since the last look at them */
    char file[256];
};

/* Stands for the place where such a thread was: nobody knows it any more */
static const char ended_place[] = "(ended between two looks)";

static void *
get(size_t size) {
    return AllocVecTags(size, AVT_Type, MEMF_SHARED, TAG_DONE);
}

static void
give_back(void *memory) {
    FreeVec(memory);
}

/* ------------------------------------------------------------------ names */

static struct name **
name_bucket(struct sampler *s, uint32 key) {
    key *= 2654435761u;
    return &s->names[(key >> 12) % NAMES];
}

/* The same pointer for the same text */
static const char *
text_of(struct sampler *s, const char *text) {
    uint32 key = 5381;
    const char *p;
    struct name **bucket, *n;

    for (p = text; *p != '\0'; p++)
        key = key * 33 + (unsigned char) *p;
    bucket = name_bucket(s, key);
    for (n = *bucket; n != NULL; n = n->next)
        if (n->address == NULL && strcmp(n->text, text) == 0)
            return n->text;
    n = get(sizeof(*n) + strlen(text) + 1);
    if (n == NULL)
        return NULL;
    n->address = NULL;
    strcpy(n->buffer, text);
    n->text = n->buffer;
    n->next = *bucket;
    *bucket = n;
    return n->text;
}

static const char *
name_of(void *context, const void *address) {
    struct sampler *s = context;
    struct DebugIFace *IDebug = s->IDebug;
    struct name **bucket = name_bucket(s, (uint32) address), *n;
    struct DebugSymbol *symbol;
    char text[128];

    if (address == ended_place)
        return ended_place;
    for (n = *bucket; n != NULL; n = n->next)
        if (n->address == address)
            return n->text;
    symbol = IDebug != NULL ? ObtainDebugSymbol(address, NULL) : NULL;
    if (symbol == NULL)
        snprintf(text, sizeof(text), "%p", address);
    else {
        const char *module = symbol->Name != NULL ? FilePart(symbol->Name) : "?";

        if (symbol->SourceFunctionName != NULL)
            snprintf(text, sizeof(text), "%s", symbol->SourceFunctionName);
        else if (symbol->Type == DEBUG_SYMBOL_MODULE || symbol->Type == DEBUG_SYMBOL_MODULE_STABS)
            /* Without names a place is 256 bytes wide */
            snprintf(text, sizeof(text), "%s+0x%lx", module, (unsigned long) symbol->SegmentOffset & ~0xfful);
        else
            snprintf(text, sizeof(text), "[%s]", module);
        ReleaseDebugSymbol(symbol);
    }
    n = get(sizeof(*n));
    if (n == NULL)
        return NULL;
    n->address = address;
    n->text = text_of(s, text);
    bucket = name_bucket(s, (uint32) address);
    n->next = *bucket;
    *bucket = n;
    return n->text;
}

static void
names_end(struct sampler *s) {
    struct name *n, *next;
    int i;

    for (i = 0; i < NAMES; i++) {
        for (n = s->names[i]; n != NULL; n = next) {
            next = n->next;
            FreeVec(n);
        }
    }
}

/* ---------------------------------------------------------------- samples */

/* The calls of a task that does not run now: the place it is at, its link register, and the stack. */
static int
calls_of(struct sampler *s, struct Task *task, const void **frames) {
    struct DebugIFace *IDebug = s->IDebug;
    static const uint32 parts = RTCF_SPECIAL | RTCF_STATE | RTCF_GENERAL;
    struct ExceptionContext context;
    uint32 low = (uint32) task->tc_SPLower, high = (uint32) task->tc_SPUpper, frame, next;
    int n = 0;

    memset(&context, 0, sizeof(context));
    ReadTaskContext(task, &context, parts);
    frames[n++] = (const void *) context.ip;
    frames[n++] = (const void *) (context.lr - 4);
#if !defined(__arm__) && !defined(__aarch64__)
    frame = context.gpr[1];
    if (frame < low || frame >= high || (frame & 3) != 0)
        return n;
    while (n < SAMPLE_DEPTH) {
        next = *(uint32 *) frame;
        if (next <= frame || (next & 3) != 0 || next + 8 > high || ((uint32 *) next)[1] == 0)
            break;
        /* The call is before the address it returns to */
        frames[n++] = (const void *) (((uint32 *) next)[1] - 4);
        frame = next;
    }
#endif
    return n;
}

static void
look(struct sampler *s) {
    const void *frames[SAMPLE_DEPTH];
    int i, depth;

    for (i = 0; i < MAX_TASKS; i++) {
        struct watched *w = &s->tasks[i];
        const char *name = NULL;
        uint64 ticks = 0, now;

        if (w->task == NULL)
            continue;
        Forbid();
        if (w->task != NULL && (now = __cpu_clock_ticks(w->cc)) != w->seen) {
            ticks = now - w->seen;
            w->seen = now;
            name = w->name;
            depth = calls_of(s, w->task, frames);
        }
        Permit();
        if (ticks != 0)
            sample_table_add(&s->table, name, frames, depth, ticks);
    }
}

static void
sampler_process(void) {
    struct sampler *s = ((struct Process *) FindTask(NULL))->pr_Task.tc_UserData;
    struct MsgPort *port = AllocSysObjectTags(ASOT_PORT, TAG_DONE);
    struct TimeRequest *request = AllocSysObjectTags(ASOT_IOREQUEST, ASOIOR_Size, sizeof(*request),
                                                     ASOIOR_ReplyPort, port, TAG_DONE);

    if (request != NULL && OpenDevice(TIMERNAME, UNIT_MICROHZ, (struct IORequest *) request, 0) == 0) {
        s->ready = TRUE;
        Signal(s->parent, 1UL << s->signal);
        while (!s->stop) {
            request->Request.io_Command = TR_ADDREQUEST;
            request->Time.Seconds = 0;
            request->Time.Microseconds = 1000000 / s->rate;
            DoIO((struct IORequest *) request);
            look(s);
        }
        CloseDevice((struct IORequest *) request);
    }
    if (request != NULL)
        FreeSysObject(ASOT_IOREQUEST, request);
    if (port != NULL)
        FreeSysObject(ASOT_PORT, port);
    /* To the end of this process nobody takes its code away */
    Forbid();
    s->process = NULL;
    Signal(s->parent, 1UL << s->signal);
}

void
__sampler_add(struct _clib4 *__clib4, struct Task *task, const struct __cpu_clock *cc) {
    struct sampler *s = __clib4->__sampler;
    int i;

    if (s == NULL)
        return;
    Forbid();
    for (i = 0; i < MAX_TASKS && s->tasks[i].task != NULL; i++)
        ;
    if (i < MAX_TASKS) {
        s->tasks[i].cc = cc;
        s->tasks[i].seen = 0;
        /* All threads are one: they have the same name as a rule, and many come and go */
        s->tasks[i].name = task == (struct Task *) __clib4->self ? "main" : "threads";
        s->tasks[i].task = task;
    } else
        s->unwatched++;
    Permit();
}

void
__sampler_remove(struct _clib4 *__clib4, struct Task *task) {
    struct sampler *s = __clib4->__sampler;
    int i;

    if (s == NULL)
        return;
    Forbid();
    for (i = 0; i < MAX_TASKS; i++) {
        if (s->tasks[i].task == task) {
            s->tasks[i].task = NULL;
            s->ended += s->tasks[i].cc->total - s->tasks[i].seen;
        }
    }
    Permit();
}

void
__sampler_start(struct _clib4 *__clib4) {
    struct sampler *s;
    TEXT file[sizeof(s->file)], text[16];
    LONG rate;

    if (GetVar("CLIB4_PROFILE", file, sizeof(file), 0) <= 0 || !__clib4->__cpu_main.counting)
        return;
    s = AllocVecTags(sizeof(*s), AVT_Type, MEMF_SHARED, AVT_ClearWithValue, 0, TAG_DONE);
    if (s == NULL)
        return;
    strcpy(s->file, file);
    s->clib4 = __clib4;
    s->parent = FindTask(NULL);
    s->signal = AllocSignal(-1);
    s->rate = RATE;
    if (GetVar("CLIB4_PROFILE_RATE", text, sizeof(text), 0) > 0 && StrToLong(text, &rate) > 0 && rate > 0)
        s->rate = rate > MAX_RATE ? MAX_RATE : rate;
    GetCPUInfoTags(GCIT_TimeBaseSpeed, &s->timebase, TAG_DONE);
    s->IDebug = (struct DebugIFace *) GetInterface((struct Library *) IExec->Data.LibBase, "debug", 1, NULL);
    if (s->signal == -1 || s->IDebug == NULL || !sample_table_init(&s->table, get, give_back))
        goto failed;

    __clib4->__sampler = s;
    __sampler_add(__clib4, s->parent, &__clib4->__cpu_main);
    SetSignal(0, 1UL << s->signal);
    s->process = CreateNewProcTags(NP_Name, "clib4 sampler", NP_Start, sampler_process, NP_UserData, s, NP_Priority, 20,
                                   NP_CurrentDir, ZERO, NP_Child, TRUE, TAG_END);
    if (s->process != NULL)
        Wait(1UL << s->signal);
    if (s->ready)
        return;
    __clib4->__sampler = NULL;
    sample_table_end(&s->table);

failed:
    if (s->IDebug != NULL)
        DropInterface((struct Interface *) s->IDebug);
    if (s->signal != -1)
        FreeSignal(s->signal);
    FreeVec(s);
}

static void
flush(struct sampler *s) {
    if (s->used > 0)
        Write(s->out, s->buffer, s->used);
    s->used = 0;
}

static void
put(void *context, const char *text, size_t length) {
    struct sampler *s = context;

    while (length > 0) {
        size_t n = sizeof(s->buffer) - s->used;

        if (n > length)
            n = length;
        memcpy(s->buffer + s->used, text, n);
        s->used += n;
        text += n;
        length -= n;
        if (s->used == sizeof(s->buffer))
            flush(s);
    }
}

void
__sampler_end(struct _clib4 *__clib4) {
    struct sampler *s = __clib4->__sampler;
    struct sample *e;
    size_t i;

    if (s == NULL)
        return;
    s->stop = TRUE;
    while (s->process != NULL)
        Wait(1UL << s->signal);
    __clib4->__sampler = NULL;
    if (s->ended != 0) {
        const void *place = ended_place;

        sample_table_add(&s->table, "threads", &place, 1, s->ended);
    }

    /* Time base ticks are microseconds from here on */
    for (i = 0; i < s->table.buckets; i++)
        for (e = s->table.table[i]; e != NULL; e = e->next)
            e->weight = (e->weight * 1000000 + s->timebase / 2) / s->timebase;

    s->out = Open(s->file, MODE_NEWFILE);
    if (s->out != ZERO) {
        if (!sample_table_write(&s->table, TRUE, name_of, put, s) || s->table.missed != 0)
            DebugPrintF("[clib4] not enough memory for all of the profile\n");
        flush(s);
        Close(s->out);
    } else
        DebugPrintF("[clib4] cannot write the profile to %s\n", s->file);
    if (s->unwatched != 0)
        DebugPrintF("[clib4] %lu threads are not in the profile\n", s->unwatched);

    names_end(s);
    sample_table_end(&s->table);
    DropInterface((struct Interface *) s->IDebug);
    FreeSignal(s->signal);
    FreeVec(s);
}
