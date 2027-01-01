/*
 * $Id: wmem_allocator_guard.h,v 1.0 2026-12-31 00:00:00 clib4devs Exp $
 *
 * The allocator for finding memory errors (see guard_heap.h), with the pages and the MMU of AmigaOS.
 */

#ifndef __WMEM_ALLOCATOR_GUARD_H__
#define __WMEM_ALLOCATOR_GUARD_H__

#include "wmem_core.h"

void wmem_guard_allocator_init(wmem_allocator_t *allocator);

#endif /* __WMEM_ALLOCATOR_GUARD_H__ */
