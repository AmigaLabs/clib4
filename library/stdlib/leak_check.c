/*
 * $Id: stdlib_leak_check.c,v 1.0 2026-12-31 00:00:00 clib4devs Exp $
 *
 * CLIB4_LEAK_CHECK: what a program did not give back when it ends: memory from malloc(), by who asked for it, open
 * files and sockets, and signals. The memory and the files are given back by clib4 in any case; signals belong to the
 * process, which is the Shell's for a program that was started there.
 */

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#ifndef _STDLIB_MEMORY_H
#include "stdlib_memory.h"
#endif /* _STDLIB_MEMORY_H */

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

#include <libraries/elf.h>
#include <proto/dos.h>
#include <proto/elf.h>

#include "debug/report.h"
#include "leak_table.h"

/* clib4.library's own, which stays when the program's is gone */
extern struct ElfIFace *__IElf;

#define SHOWN     20 /* groups of allocations that are named */
#define MAX_AREAS 256

struct leak_check {
    struct leak_table table;
    ULONG signals;
    struct leak_area areas[MAX_AREAS];
    size_t area_count;
};

static struct leak_check *
check_of(struct _clib4 *__clib4) {
    wmem_allocator_t *allocator = __clib4->__wmem_allocator;

    return allocator != NULL ? allocator->leaks : NULL;
}

static void *
get(size_t size) {
    return AllocVecTags(size, AVT_Type, MEMF_SHARED, TAG_DONE);
}

static void
give_back(void *memory) {
    FreeVec(memory);
}

void
__leak_check_add(wmem_allocator_t *allocator, const void *data, size_t size) {
    struct leak_check *c = allocator->leaks;
    void *callers[LEAK_FRAMES];

    __get_callers(callers, LEAK_FRAMES);
    leak_table_add(&c->table, data, size, callers);
}

void
__leak_check_remove(wmem_allocator_t *allocator, const void *data) {
    struct leak_check *c = allocator->leaks;

    leak_table_remove(&c->table, data);
}

void
__leak_check_start(struct _clib4 *__clib4) {
    wmem_allocator_t *allocator = __clib4->__wmem_allocator;
    struct leak_check *c;
    TEXT text[8];

    if (GetVar("CLIB4_LEAK_CHECK", text, sizeof(text), 0) <= 0 || text[0] == '0' || allocator == NULL)
        return;
    c = get(sizeof(*c));
    if (c == NULL)
        return;
    memset(c, 0, sizeof(*c));
    if (!leak_table_init(&c->table, get, give_back)) {
        give_back(c);
        return;
    }
    c->signals = ((struct Task *) __clib4->self)->tc_SigAlloc;
    allocator->leaks = c;
}

static void
show(const struct leak_table *t, int reachable) {
    struct leak_group *groups;
    size_t count, i;

    groups = leak_table_groups(t, reachable, &count);
    if (groups == NULL)
        return;
    for (i = 0; i < count && i < SHOWN; i++) {
        __report("  %lu bytes in %lu allocations, by:\n", (unsigned long) groups[i].bytes,
                 (unsigned long) groups[i].count);
        __report_callers(groups[i].callers, LEAK_FRAMES);
    }
    if (count > SHOWN)
        __report("  and %lu other places\n", (unsigned long) (count - SHOWN));
    give_back(groups);
}

void
__leak_check_show(struct _clib4 *__clib4) {
    struct leak_check *c = check_of(__clib4);

    if (c == NULL)
        return;
    __report("*** clib4: %lu allocations are in use\n", (unsigned long) c->table.count);
    show(&c->table, 0);
}

/* The data of the program */
static void
add_areas(struct leak_check *c, Elf32_Handle elf) {
    struct ElfIFace *IElf = __IElf;
    uint32 sections = 0, i;

    GetElfAttrsTags(elf, EAT_NumSections, &sections, TAG_DONE);
    for (i = 0; i < sections && c->area_count < MAX_AREAS; i++) {
        Elf32_Shdr *header = GetSectionHeaderTags(elf, GST_SectionIndex, i, TAG_DONE);
        APTR start;

        if (header == NULL || (header->sh_flags & (SWF_WRITE | SWF_ALLOC)) != (SWF_WRITE | SWF_ALLOC))
            continue;
        start = GetSectionTags(elf, GST_SectionIndex, i, TAG_DONE);
        if (start == NULL || header->sh_size == 0)
            continue;
        c->areas[c->area_count].start = start;
        c->areas[c->area_count].length = header->sh_size;
        c->area_count++;
    }
}

static void
add_program(struct leak_check *c) {
    struct ElfIFace *IElf = __IElf;
    BPTR segments = GetProcSegList(NULL, GPSLF_RUN | GPSLF_SEG);
    Elf32_Handle elf = NULL;

    if (segments == ZERO || GetSegListInfoTags(segments, GSLI_ElfHandle, &elf, TAG_DONE) != 1 || elf == NULL)
        return;
    /* As it is, the handle has no file to read the sections from */
    elf = OpenElfTags(OET_ElfHandle, elf, OET_ReadOnlyCopy, TRUE, TAG_DONE);
    if (elf == NULL)
        return;
    /* Not its shared objects: GetSOHandles() is missing in the elf.library of AmigaOS 4.1, which has no more functions
     * than up to DLSym(). */
    add_areas(c, elf);
    CloseElfTags(elf, CET_ReClose, TRUE, TAG_DONE);
}

void
__leak_check_files(struct _clib4 *__clib4) {
    struct leak_check *c = check_of(__clib4);
    int i;

    if (c == NULL)
        return;
    for (i = 3; i < __clib4->__num_fd; i++) {
        struct fd *fd = __clib4->__fd[i];

        if (fd != NULL && (fd->fd_Flags & FDF_IN_USE) != 0)
            __report("*** clib4: %s %d was not closed\n", (fd->fd_Flags & FDF_IS_SOCKET) != 0 ? "socket" : "file", i);
    }

    /* Now, while what belongs to clib4 is in its place: the environment for instance, whose strings nobody frees */
    add_program(c);
    c->areas[c->area_count < MAX_AREAS ? c->area_count++ : 0] = (struct leak_area) {__clib4, sizeof(*__clib4)};
    if (!leak_table_mark(&c->table, c->areas, c->area_count))
        __report("*** clib4: no memory to tell what the program can still reach\n");
}

static void
totals(const struct leak_table *t, int reachable, size_t *count, size_t *bytes) {
    size_t i;

    *count = *bytes = 0;
    for (i = 0; i < t->buckets; i++) {
        const struct leak_entry *e;

        for (e = t->table[i]; e != NULL; e = e->next) {
            if (e->reachable == reachable) {
                ++*count;
                *bytes += e->size;
            }
        }
    }
}

void
__leak_check_end(struct _clib4 *__clib4) {
    struct leak_check *c = check_of(__clib4);
    size_t count, bytes;
    ULONG signals;

    if (c == NULL)
        return;
    /* Nothing of the report is to be noted */
    ((wmem_allocator_t *) __clib4->__wmem_allocator)->leaks = NULL;

    signals = ((struct Task *) __clib4->self)->tc_SigAlloc & ~c->signals;
    if (signals != 0)
        __report("*** clib4: signals were not freed, mask 0x%08lx\n", (unsigned long) signals);

    totals(&c->table, 0, &count, &bytes);
    if (count > 0) {
        __report("*** clib4: %lu bytes in %lu allocations were lost\n", (unsigned long) bytes, (unsigned long) count);
        show(&c->table, 0);
    }
    totals(&c->table, 1, &count, &bytes);
    if (count > 0)
        __report("*** clib4: %lu bytes in %lu allocations were not freed, but pointers to them were there\n",
                 (unsigned long) bytes, (unsigned long) count);
    if (c->table.missed > 0)
        __report("*** clib4: %lu allocations were not watched for want of memory\n", (unsigned long) c->table.missed);

    leak_table_end(&c->table);
    give_back(c);
}
