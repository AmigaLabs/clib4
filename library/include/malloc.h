/*
 * $Id: malloc.h,v 1.0 2021-01-10 10:50:49 clib4devs Exp $
*/

#ifndef _MALLOC_H
#define _MALLOC_H

#include <features.h>

#include <stddef.h>
#include <stdio.h>

#define SIZE_ALIGN (4 * sizeof(size_t))
#define SIZE_MASK (-SIZE_ALIGN)

__BEGIN_DECLS

/* Allocate SIZE bytes allocated to ALIGNMENT bytes.  */
extern void *memalign(size_t alignment, size_t size);

/* Return the usable size of a block allocated by malloc(). */
extern size_t malloc_usable_size(void *ptr);

/* What the allocator has and what of it is in use, in bytes. Allocations too
 * large for a block of the allocator have a block of their own: they are
 * counted in hblks and hblkhd only, as those by mmap() are in glibc. */
struct mallinfo2 {
    size_t arena;    /* blocks from the system, without those of hblkhd */
    size_t ordblks;  /* number of free pieces in them */
    size_t smblks;   /* always 0 */
    size_t hblks;    /* number of allocations with a block of their own */
    size_t hblkhd;   /* bytes in them */
    size_t usmblks;  /* always 0 */
    size_t fsmblks;  /* always 0 */
    size_t uordblks; /* in use, with what the allocator needs itself: arena - fordblks */
    size_t fordblks; /* free */
    size_t keepcost; /* always 0 */
};

extern struct mallinfo2 mallinfo2(void);

/* The same with int. A number that does not fit is INT_MAX. */
struct mallinfo {
    int arena;
    int ordblks;
    int smblks;
    int hblks;
    int hblkhd;
    int usmblks;
    int fsmblks;
    int uordblks;
    int fordblks;
    int keepcost;
};

extern struct mallinfo mallinfo(void);

/* clib4 extension: dump the internal state of the per-process memory
 * allocator (every OS block, chunk and live allocation, plus summary
 * totals) on the serial port via DebugPrintF(). Intended for debugging
 * memory usage and leaks. */
extern void malloc_dump(void);

__END_DECLS

#endif //_MALLOC_H
