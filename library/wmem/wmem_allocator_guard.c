/*
 * $Id: wmem_allocator_guard.c,v 1.0 2026-12-31 00:00:00 clib4devs Exp $
 */

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#ifndef _STDLIB_MEMORY_H
#include "stdlib_memory.h"
#endif /* _STDLIB_MEMORY_H */

#include <exec/interrupts.h>
#include <proto/dos.h>

#include "debug/report.h"
#include "guard_heap.h"
#include "wmem_allocator_guard.h"

#define KEEP_MB     32 /* freed memory that stays closed, unless CLIB4_MEMORY_KEEP says how much */
#define ARMED       64 /* tasks that are known to have the trap */
#define SHOWN       20 /* allocations that a dump names */

typedef struct _wmem_guard_allocator_t {
    struct guard_heap heap;
    wmem_allocator_t *allocator;
    struct Task *armed[ARMED];
    /* An access to closed memory: what the task was doing */
    struct Task *volatile faulting;
    struct ExceptionContext fault;
} wmem_guard_allocator_t;

/* guard_heap's calls come without a context. This one is the same for all programs and never goes. */
static struct MMUIFace *mmu;

static void
protect(void *pages, size_t length, ULONG access) {
    struct MMUIFace *IMMU = mmu;
    APTR stack = SuperState();
    ULONG now = GetMemoryAttrs(pages, 0);

    SetMemoryAttrs(pages, length, (now & ~MEMATTRF_RW_MASK) | access);
    if (stack != NULL)
        UserState(stack);
}

static void *
get(size_t length, size_t alignment) {
    return AllocVecTags(length, AVT_Type, MEMF_SHARED, AVT_Alignment, alignment, TAG_DONE);
}

static void
give_back(void *pages, size_t length) {
    (void) length;
    FreeVec(pages);
}

static void
close_pages(void *pages, size_t length) {
    protect(pages, length, MEMATTRF_SUPER_RW);
}

static void
open_pages(void *pages, size_t length) {
    protect(pages, length, MEMATTRF_SUPER_RW_USER_RW);
}

static void *
node_get(size_t size) {
    return AllocVecTags(size, AVT_Type, MEMF_SHARED, TAG_DONE);
}

static void
node_free(void *node) {
    FreeVec(node);
}

static const struct guard_system os4 = {get, give_back, close_pages, open_pages, node_get, node_free, __get_callers};

/* "0x... is 4 bytes after the 100 bytes at 0x..., freed before", and who made and freed them */
static void
describe(const void *address, const struct guard_block *b) {
    const char *p = address;
    const char *state = b->freed ? ", which were freed" : "";

    if (p < b->data)
        __report("  %p is %lu bytes before the %lu bytes at %p%s\n", p, (unsigned long) (b->data - p),
                 (unsigned long) b->size, b->data, state);
    else if (p >= b->data + b->size)
        __report("  %p is %lu bytes after the %lu bytes at %p%s\n", p, (unsigned long) (p - (b->data + b->size)),
                 (unsigned long) b->size, b->data, state);
    else
        __report("  %p is %lu bytes into the %lu bytes at %p%s\n", p, (unsigned long) (p - b->data),
                 (unsigned long) b->size, b->data, state);
    __report("  allocated by:\n");
    __report_callers(b->allocated_by, GUARD_FRAMES);
    if (b->freed) {
        __report("  freed by:\n");
        __report_callers(b->freed_by, GUARD_FRAMES);
    }
}

static void
now_from(void) {
    void *callers[GUARD_FRAMES];

    __get_callers(callers, GUARD_FRAMES);
    __report("  now from:\n");
    __report_callers(callers, GUARD_FRAMES);
}

#if !defined(__arm__) && !defined(__aarch64__)
/*
 * An access to closed memory ends in trap(), which runs in the exception and can print next to nothing. It lets the
 * task go on in report_fault() instead, as if that had been called at the access. After the report the task does an
 * access to the same address, which comes to trap() again: this time it puts the task back to where it was and leaves
 * the rest to the system, whose crash report then shows the place of the error.
 */
extern void __guard_fault_again(void);
__asm__(".globl __guard_fault_again\n"
        "__guard_fault_again:\n"
        "   lbz 0,0(3)\n"
        "   b __guard_fault_again\n");

static const void *
report_fault(wmem_guard_allocator_t *guard, const void *address) {
    const struct guard_block *b = guard_heap_at(&guard->heap, address);
    void *from[2] = {(void *) (guard->fault.ip + 4), NULL};

    /* Whether it read or wrote, not all CPUs say */
    __report("\n*** clib4: access to memory that is not the program's, task \"%s\"\n",
             ((struct Node *) FindTask(NULL))->ln_Name);
    if (b != NULL)
        describe(address, b);
    __report("  accessed by:\n");
    __report_callers(from, 1);
    return address;
}

static ULONG
trap(struct ExceptionContext *context, struct ExecBase *SysBase, APTR data) {
    wmem_guard_allocator_t *guard = data;
    struct Task *me = SysBase->ThisTask;
    uint32 sp;
    int i;

    if (guard->faulting == me) {
        /* Back from the report. The registers that a function keeps are as they were. */
        for (i = 0; i < 14; i++)
            context->gpr[i] = guard->fault.gpr[i];
        context->ip = guard->fault.ip;
        context->cr = guard->fault.cr;
        context->xer = guard->fault.xer;
        context->ctr = guard->fault.ctr;
        context->lr = guard->fault.lr;
        return FALSE;
    }
    if (guard->faulting != NULL || guard_heap_at(&guard->heap, (void *) context->dar) == NULL)
        return FALSE;
    guard->faulting = me;
    guard->fault = *context;
    /* A new frame, below what a function may use without one */
    sp = (context->gpr[1] - 512) & ~15u;
    *(uint32 *) sp = context->gpr[1];
    context->gpr[1] = sp;
    context->gpr[3] = (uint32) guard;
    context->gpr[4] = context->dar;
    context->lr = (uint32) __guard_fault_again;
    context->ip = (uint32) report_fault;
    return TRUE;
}

/* Each task has its traps for itself: they are set the first time one comes by. */
static void
arm(wmem_guard_allocator_t *guard) {
    struct Task *me = FindTask(NULL);
    struct Task **known = &guard->armed[((uint32) me >> 5) % ARMED];

    if (*known != me) {
        *known = me;
        SetTaskTrap(TRAPNUM_DATA_SEGMENT_VIOLATION, trap, guard);
    }
}

static void
disarm(void) {
    SetTaskTrap(TRAPNUM_DATA_SEGMENT_VIOLATION, NULL, NULL);
}
#else
static void arm(wmem_guard_allocator_t *guard) { (void) guard; }
static void disarm(void) {}
#endif

static void *
wmem_guard_alloc(void *private_data, const size_t size, int32_t alignment) {
    wmem_guard_allocator_t *guard = private_data;

    arm(guard);
    return guard_heap_alloc(&guard->heap, size, alignment);
}

static void
wmem_guard_free(void *private_data, void *ptr) {
    wmem_guard_allocator_t *guard = private_data;
    const struct guard_block *b;
    const char *at;

    arm(guard);
    switch (guard_heap_free(&guard->heap, ptr, &b, &at)) {
        case GUARD_OK:
            return;
        case GUARD_TWICE:
            __report("\n*** clib4: memory freed twice\n");
            describe(ptr, b);
            break;
        case GUARD_UNKNOWN:
            __report("\n*** clib4: free() or realloc() of %p, which malloc() did not return\n", ptr);
            if (b != NULL)
                describe(ptr, b);
            break;
        case GUARD_WRITTEN:
            __report("\n*** clib4: memory written that is not the program's, found when it was freed\n");
            describe(at, b);
            break;
    }
    now_from();
    /* The caller ends the program, once it has given up the lock */
    guard->allocator->failed = true;
}

static size_t
wmem_guard_size(void *private_data, const void *ptr) {
    wmem_guard_allocator_t *guard = private_data;
    const struct guard_block *b = guard_heap_find(&guard->heap, ptr);

    return b != NULL ? b->size : 0;
}

static void *
wmem_guard_realloc(void *private_data, void *ptr, const size_t size, int32_t alignment) {
    wmem_guard_allocator_t *guard = private_data;
    const struct guard_block *b = guard_heap_find(&guard->heap, ptr);
    void *data;

    if (b == NULL) {
        /* Says what is wrong with it */
        wmem_guard_free(private_data, ptr);
        return NULL;
    }
    /* Always at a new place: old pointers to it are found */
    data = wmem_guard_alloc(private_data, size, alignment);
    if (data != NULL) {
        memcpy(data, ptr, b->size < size ? b->size : size);
        wmem_guard_free(private_data, ptr);
    }
    return data;
}

static int
report_written(wmem_guard_allocator_t *guard) {
    const char *at;
    const struct guard_block *b = guard_heap_written(&guard->heap, &at);

    if (b == NULL)
        return 0;
    __report("\n*** clib4: memory written that is not the program's\n");
    describe(at, b);
    return 1;
}

static void
wmem_guard_free_all(void *private_data) {
    wmem_guard_allocator_t *guard = private_data;
    int before = guard->heap.before;
    size_t keep = guard->heap.keep;

    report_written(guard);
    guard_heap_end(&guard->heap);
    guard_heap_init(&guard->heap, &os4, before, keep);
}

static void
wmem_guard_gc(void *private_data) {
    (void) private_data;
}

static void
wmem_guard_cleanup(void *private_data) {
    wmem_guard_allocator_t *guard = private_data;

    disarm();
    guard_heap_end(&guard->heap);
    wmem_free(NULL, guard);
}

static void
wmem_guard_dump(void *private_data) {
    wmem_guard_allocator_t *guard = private_data;
    const struct guard_block *b;
    size_t i, shown = 0;

    DebugPrintF("[clib4 dump]   %lu allocations in %lu bytes of pages, %lu bytes freed and closed\n",
                (unsigned long) guard->heap.in_use_count, (unsigned long) guard->heap.in_use,
                (unsigned long) guard->heap.kept);
    for (i = 0; i < guard->heap.buckets; i++) {
        for (b = guard->heap.table[i]; b != NULL; b = b->next) {
            if (!b->freed && shown++ < SHOWN)
                DebugPrintF("[clib4 dump]   %lu bytes at 0x%08lx, by 0x%08lx 0x%08lx 0x%08lx\n", (unsigned long) b->size,
                            (unsigned long) b->data, (unsigned long) b->allocated_by[3],
                            (unsigned long) b->allocated_by[4], (unsigned long) b->allocated_by[5]);
        }
    }
    report_written(guard);
}

static void
wmem_guard_info(void *private_data, struct mallinfo2 *info) {
    wmem_guard_allocator_t *guard = private_data;

    info->uordblks = guard->heap.in_use;
    info->fordblks = guard->heap.kept;
    info->arena = guard->heap.in_use + guard->heap.kept;
    info->ordblks = guard->heap.blocks - guard->heap.in_use_count;
}

void
wmem_guard_allocator_init(wmem_allocator_t *allocator) {
    wmem_guard_allocator_t *guard = wmem_new(NULL, wmem_guard_allocator_t);
    TEXT text[16];
    size_t keep = KEEP_MB;

    allocator->walloc = &wmem_guard_alloc;
    allocator->wrealloc = &wmem_guard_realloc;
    allocator->wfree = &wmem_guard_free;
    allocator->wsize = &wmem_guard_size;
    allocator->free_all = &wmem_guard_free_all;
    allocator->gc = &wmem_guard_gc;
    allocator->cleanup = &wmem_guard_cleanup;
    allocator->dump = &wmem_guard_dump;
    allocator->info = &wmem_guard_info;
    allocator->private_data = guard;

    if (guard == NULL)
        return;
    memset(guard, 0, sizeof(*guard));
    guard->allocator = allocator;
    if (mmu == NULL)
        mmu = (struct MMUIFace *) GetInterface((struct Library *) IExec->Data.LibBase, "mmu", 1, NULL);
    if (GetVar("CLIB4_MEMORY_KEEP", text, sizeof(text), 0) > 0)
        keep = strtoul(text, NULL, 10);
    if (keep > 1024)
        keep = 1024;
    if (mmu == NULL || !guard_heap_init(&guard->heap, &os4, allocator->type == WMEM_ALLOCATOR_GUARD_BEFORE, keep << 20)) {
        wmem_free(NULL, guard);
        allocator->private_data = NULL;
    }
}
