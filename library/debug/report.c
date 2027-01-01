/*
 * $Id: debug_report.c,v 1.0 2026-12-31 00:00:00 clib4devs Exp $
 */

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#include <proto/dos.h>
#include <stdarg.h>

#include "report.h"

void
__report(const char *format, ...) {
    char text[402];
    BPTR out = ErrorOutput();
    va_list args;
    int length;

    va_start(args, format);
    length = vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    if (length < 0)
        return;
    if (length > (int) sizeof(text) - 1)
        length = sizeof(text) - 1;
    if (out == ZERO)
        out = Output();
    if (out != ZERO)
        Write(out, text, length);
    DebugPrintF("%s", text);
}

void
__report_callers(void *const *callers, int count) {
    /* The program's own interface is gone when the last reports are made */
    struct DebugIFace *IDebug = (struct DebugIFace *)
        GetInterface((struct Library *) IExec->Data.LibBase, "debug", 1, NULL);
    int i = 0, k;

    /* The library's functions at the start: to the last of them */
    for (k = 0; IDebug != NULL && k < count && callers[k] != NULL; k++) {
        struct DebugSymbol *s = ObtainDebugSymbol((char *) callers[k] - 4, NULL);
        int ours = s != NULL && s->Name != NULL && strstr(s->Name, "clib4.library") != NULL;

        if (s != NULL)
            ReleaseDebugSymbol(s);
        if (!ours)
            break;
        i = k;
    }
    for (; i < count && callers[i] != NULL; i++) {
        /* The call is before the address it returns to */
        struct DebugSymbol *s = IDebug != NULL ? ObtainDebugSymbol((char *) callers[i] - 4, NULL) : NULL;

        if (s == NULL) {
            __report("    %p\n", callers[i]);
            continue;
        }
        if (s->SourceFunctionName != NULL && s->SourceFileName != NULL && s->SourceLineNumber != 0)
            __report("    %p %s (%s:%lu) in %s\n", callers[i], s->SourceFunctionName, s->SourceFileName,
                     (unsigned long) s->SourceLineNumber, s->Name != NULL ? s->Name : "?");
        else if (s->SourceFunctionName != NULL)
            __report("    %p %s in %s\n", callers[i], s->SourceFunctionName, s->Name != NULL ? s->Name : "?");
        else
            __report("    %p segment %lu + 0x%lx in %s\n", callers[i], (unsigned long) s->SegmentNumber,
                     (unsigned long) s->SegmentOffset, s->Name != NULL ? s->Name : "?");
        ReleaseDebugSymbol(s);
    }
    if (IDebug != NULL)
        DropInterface((struct Interface *) IDebug);
}

void
__get_callers(void **callers, int count) {
    int n = 0;

#if defined(__arm__) || defined(__aarch64__)
    /* No chain of stack frames there */
    callers[n++] = __builtin_return_address(0);
#else
    struct Task *me = FindTask(NULL);
    uintptr_t low = (uintptr_t) me->tc_SPLower, high = (uintptr_t) me->tc_SPUpper;
    uintptr_t frame = (uintptr_t) __builtin_frame_address(0), next;

    /* Each frame begins with the address of the one before, and there, one word on, is where its function returns
     * to. A stack that a program made itself lies elsewhere: then only the direction is checked. */
    if (frame < low || frame >= high)
        low = high = 0;
    while (n < count) {
        next = *(uintptr_t *) frame;
        if (next <= frame || (next & 3) != 0 || (high != 0 && next + 8 > high))
            break;
        if (((void **) next)[1] == NULL)
            break;
        callers[n++] = ((void **) next)[1];
        frame = next;
    }
#endif
    while (n < count)
        callers[n++] = NULL;
}
