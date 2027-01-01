/*
 * $Id: ubsan_system.c,v 1.0 2026-12-31 12:00:00 clib4devs Exp $
 *
 * What a report needs from the system. Only __ubsan_readable() is special
 * to AmigaOS; elsewhere, where the other files are tested, all memory is
 * taken to be readable.
 */
#include <execinfo.h>
#include <unistd.h>

#ifdef __amigaos4__
#define __NOLIBBASE__
#define __NOGLOBALIFACE__
#undef __USE_INLINE__
#include <proto/exec.h>
#endif

#include "ubsan_internal.h"

/* Straight to the file descriptor: it takes no buffer and no lock of stdio */
void
__ubsan_write(const char *data, size_t length) {
    while (length > 0) {
        ssize_t done = write(STDERR_FILENO, data, length);

        if (done <= 0)
            break;
        data += done;
        length -= (size_t) done;
    }
}

/* Can all of [ADDRESS, ADDRESS + LENGTH) be read? */
int
__ubsan_readable(uintptr_t address, size_t length) {
    if (length == 0)
        return 1;
    if (address == 0 || address + (length - 1) < address)
        return 0;

#ifdef __amigaos4__
    {
        volatile uintptr_t base_at = 4; /* volatile, or GCC warns about reading there */
        struct ExecBase *base = *(struct ExecBase **) base_at;
        struct ExecIFace *exec = (struct ExecIFace *) base->MainInterface;
        struct MMUIFace *mmu = (struct MMUIFace *) exec->GetInterface((struct Library *) base, "mmu", 1, NULL);
        const uintptr_t page = 4096, last = (address + (length - 1)) / page;
        uintptr_t i;
        int readable = 1;

        if (mmu == NULL)
            return 0;

        for (i = address / page; readable && i <= last; i++) {
            uint32_t attributes = mmu->GetMemoryAttrs((APTR) (i * page), 0);

            readable = attributes != 0 && (attributes & MEMATTRF_NOT_MAPPED) == 0;
        }
        exec->DropInterface((struct Interface *) mmu);

        return readable;
    }
#else
    return 1;
#endif
}

/*
 * The calls that led to the check, from CALLER on. Each is written at once
 * by backtrace_symbols_fd(), which needs no memory that would have to be
 * freed here.
 */
#define MAX_DEPTH 64

void
__ubsan_put_stack(struct ubsan_text *text, void *caller) {
    void *addresses[MAX_DEPTH];
    int i, depth, number = 0, start = 0;

    /* backtrace() counts a frame without an address, but does not store it */
    for (i = 0; i < MAX_DEPTH; i++)
        addresses[i] = NULL;
    depth = backtrace(addresses, MAX_DEPTH);

    /* The first ones are functions of this library */
    for (i = 0; i < depth; i++) {
        if (addresses[i] == caller) {
            start = i;
            break;
        }
    }

    for (i = start; i < depth; i++) {
        if (addresses[i] == NULL)
            continue;
        __ubsan_put(text, "    #");
        __ubsan_put_unsigned(text, (uint64_t) number++);
        __ubsan_put(text, " ");
        __ubsan_flush(text);
        backtrace_symbols_fd(&addresses[i], 1, STDERR_FILENO);
    }
    __ubsan_put(text, "\n");
}

/*
 * Keeps the reports of two threads apart. A thread may have been ended while
 * it was writing, by ^C for example, so nobody waits for more than a second.
 */
static volatile int busy;

void
__ubsan_lock(void) {
    int tries = 0;

    while (__sync_lock_test_and_set(&busy, 1) != 0 && ++tries < 500)
        usleep(2000);
}

void
__ubsan_unlock(void) {
    __sync_lock_release(&busy);
}
