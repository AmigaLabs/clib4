/*
 * $Id: stdlib_mallinfo.c,v 1.0 2026-12-31 00:00:00 clib4devs Exp $
*/

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#ifndef _STDLIB_MEMORY_H
#include "stdlib_memory.h"
#endif /* _STDLIB_MEMORY_H */

#include <limits.h>
#include <malloc.h>

struct mallinfo2
mallinfo2(void) {
    struct _clib4 *__clib4 = __CLIB4;
    struct mallinfo2 info;
    wmem_allocator_t *allocator;

    memset(&info, 0, sizeof(info));

    __memory_lock(__clib4);

    allocator = __get_wmem_allocator(__clib4);
    if (allocator != NULL && allocator->info != NULL)
        allocator->info(allocator->private_data, &info);

    __memory_unlock(__clib4);

    return info;
}

static int
as_int(size_t value) {
    return value > INT_MAX ? INT_MAX : (int) value;
}

struct mallinfo
mallinfo(void) {
    struct mallinfo2 all = mallinfo2();
    struct mallinfo info;

    memset(&info, 0, sizeof(info));
    info.arena = as_int(all.arena);
    info.ordblks = as_int(all.ordblks);
    info.hblks = as_int(all.hblks);
    info.hblkhd = as_int(all.hblkhd);
    info.uordblks = as_int(all.uordblks);
    info.fordblks = as_int(all.fordblks);

    return info;
}
