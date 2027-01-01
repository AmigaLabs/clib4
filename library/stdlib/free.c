/*
 * $Id: stdlib_free.c,v 1.15 2022-04-03 12:04:25 clib4devs Exp $
*/

/*#define DEBUG*/

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#ifndef _STDLIB_MEMORY_H
#include "stdlib_memory.h"
#endif /* _STDLIB_MEMORY_H */

#include <malloc.h>

void
__free_r(struct _clib4 *__clib4, void *ptr) {
	wmem_allocator_t *allocator;

	if (ptr == NULL || __clib4 == NULL)
		return;

	__memory_lock(__clib4);

	allocator = __get_wmem_allocator(__clib4);
	if (allocator == NULL) {
		__memory_unlock(__clib4);
		return;
	}

	if (__clib4_unlikely(allocator->leaks != NULL))
		__leak_check_remove(allocator, ptr);
	wmem_free(allocator, ptr);

	__memory_unlock(__clib4);

	/* Not with the lock held: other threads need it to end */
	if (__clib4_unlikely(allocator->failed)) {
		/* Once: the end of the program frees more */
		allocator->failed = false;
		abort();
	}
}

void
free(void *ptr) {
    struct _clib4 *__clib4 = __CLIB4;

    return __free_r(__clib4, ptr);
}
