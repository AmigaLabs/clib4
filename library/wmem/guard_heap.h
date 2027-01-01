/*
 * $Id: guard_heap.h,v 1.0 2026-12-31 00:00:00 clib4devs Exp $
 *
 * A heap for finding memory errors. Each allocation has pages of its own and
 * ends where a closed page begins (or begins where one ends), so that an access
 * outside stops the program at the very instruction. Freed memory stays closed
 * for a while, which finds its use. What the pages cannot see, a few bytes
 * between the allocation and its page, is filled with a pattern and looked at
 * when the memory is freed.
 *
 * No AmigaOS in here: what it needs of the system comes through struct
 * guard_system. The caller does the locking.
 */

#ifndef _GUARD_HEAP_H
#define _GUARD_HEAP_H

#include <stddef.h>
#include <stdint.h>

#define GUARD_PAGE    4096u /* of the MMU */
#define GUARD_FRAMES  12    /* calls remembered for each allocation and free */
#define GUARD_NEW     0xA1  /* new memory is filled with this, as in the strict allocator */
#define GUARD_MARGIN  0x9E  /* and what lies between it and its page with this */

struct guard_block {
    struct guard_block *next;       /* in its bucket */
    struct guard_block *newer;      /* freed after this one */
    char *pages;                    /* from the system */
    size_t length;                  /* of all pages, with the closed one */
    char *data;                     /* what the program has */
    size_t size;
    int freed;
    void *allocated_by[GUARD_FRAMES];
    void *freed_by[GUARD_FRAMES];
};

enum guard_error {
    GUARD_OK,
    GUARD_UNKNOWN,  /* not the start of an allocation; the block it lies in, if any */
    GUARD_TWICE,    /* freed before */
    GUARD_WRITTEN   /* the margin was written to; where: *at */
};

struct guard_system {
    /* LENGTH bytes of pages that can be read and written, the first at a multiple of ALIGNMENT, a power of two
     * and at least GUARD_PAGE. NULL if there are none. */
    void *(*get)(size_t length, size_t alignment);
    void (*give_back)(void *pages, size_t length);
    void (*close)(void *pages, size_t length); /* no access from now on */
    void (*open)(void *pages, size_t length);  /* as it was before */
    /* For the heap itself. What node_get returns need not be empty. */
    void *(*node_get)(size_t size);
    void (*node_free)(void *node);
    void (*callers)(void **frames, int count); /* the rest is NULL */
};

struct guard_heap {
    const struct guard_system *system;
    int before;                /* the closed page is before the allocation, not after it */
    size_t keep;               /* so many bytes of freed pages stay closed */
    struct guard_block **table;
    size_t buckets;            /* a power of two */
    size_t blocks;             /* in the table: in use and freed */
    struct guard_block *oldest, *newest; /* freed */
    size_t kept;               /* bytes of their pages */
    size_t in_use;             /* bytes of the pages of the others */
    size_t in_use_count;
};

/* Nonzero, or 0 without memory. */
int guard_heap_init(struct guard_heap *heap, const struct guard_system *system, int before, size_t keep);
/* Gives everything back. */
void guard_heap_end(struct guard_heap *heap);
/* ALIGNMENT is a power of two. */
void *guard_heap_alloc(struct guard_heap *heap, size_t size, size_t alignment);
/* With an error nothing is freed, but for GUARD_WRITTEN. *BLOCK: the one concerned or NULL, good until the next call. */
enum guard_error guard_heap_free(struct guard_heap *heap, void *data, const struct guard_block **block, const char **at);
/* The block of an allocation that is in use. */
const struct guard_block *guard_heap_find(const struct guard_heap *heap, const void *data);
/* The block whose pages ADDRESS lies in, also if freed. Looks at all of them. */
const struct guard_block *guard_heap_at(const struct guard_heap *heap, const void *address);
/* One in use whose margin was written to, and where; NULL if there is none. Looks at all of them. */
const struct guard_block *guard_heap_written(const struct guard_heap *heap, const char **at);

#endif /* _GUARD_HEAP_H */
