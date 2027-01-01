/*
 * $Id: stdlib_realloc.c,v 1.11 2022-04-03 10:55:03 clib4devs Exp $
*/

/*#define DEBUG*/

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#ifndef _STDLIB_MEMORY_H
#include "stdlib_memory.h"
#endif /* _STDLIB_MEMORY_H */

void *
realloc(void *ptr, size_t size) {
    void *result = NULL;
    struct _clib4 *__clib4 = __CLIB4;
    wmem_allocator_t *allocator;

    assert((int) size >= 0);

    if (size == 0) size = 4;

    __memory_lock(__clib4);

    allocator = __get_wmem_allocator(__clib4);
    if (allocator == NULL) {
        __memory_unlock(__clib4);
        return NULL;
    }

    result = wmem_realloc(allocator, ptr, size);
    if (result == NULL) {
        SHOWMSG("could not reallocate memory");
    } else if (__clib4_unlikely(allocator->leaks != NULL)) {
        __leak_check_remove(allocator, ptr);
        __leak_check_add(allocator, result, size);
    }

    __memory_unlock(__clib4);

    /* Not with the lock held: other threads need it to end */
    if (__clib4_unlikely(allocator->failed)) {
        /* Once: the end of the program frees more */
        allocator->failed = false;
        abort();
    }

    if (result == NULL)
        SHOWMSG("ouch! realloc failed");

    return result;
}
