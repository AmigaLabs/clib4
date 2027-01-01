/** @file
 *
 * Definitions for the Wireshark Memory Manager Allocator
 * Copyright 2012, Evan Huus <eapache@gmail.com>
 *
 * Wireshark - Network traffic analyzer
 * By Gerald Combs <gerald@wireshark.org>
 * Copyright 1998 Gerald Combs
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef __WMEM_ALLOCATOR_H__
#define __WMEM_ALLOCATOR_H__

#include <features.h>

#include "wmem_core.h"

#include <malloc.h>
#include <string.h>

__BEGIN_DECLS

struct _wmem_user_cb_container_t;

/* See section "4. Internal Design" of doc/README.wmem for details
 * on this structure */
struct _wmem_allocator_t {
    /* Consumer functions */
    void *(*walloc)(void *private_data, const size_t size, int32_t alignment);
    void  (*wfree)(void *private_data, void *ptr);
    void *(*wrealloc)(void *private_data, void *ptr, const size_t size, int32_t alignment);
    size_t (*wsize)(void *private_data, const void *ptr);

    /* Producer/Manager functions */
    void  (*free_all)(void *private_data);
    void  (*gc)(void *private_data);
    void  (*cleanup)(void *private_data);

    /* Debug helper: walk the allocator's internal structures and print
     * every OS block / chunk / allocation on the serial port via
     * DebugPrintF(). May be NULL. See wmem_dump_allocator(). */
    void  (*dump)(void *private_data);

    /* Adds up what the allocator has, for mallinfo2(). 'info' is all zero. */
    void  (*info)(void *private_data, struct mallinfo2 *info);

    /* An error in the program was found and reported: it ends as soon as the lock is free. */
    bool failed;
    /* What CLIB4_LEAK_CHECK keeps (stdlib/leak_check.c), or NULL. */
    void *leaks;

    /* Callback List */
    struct _wmem_user_cb_container_t *callbacks;

    /* Implementation details */
    void                        *private_data;
    enum _wmem_allocator_type_t  type;
    bool                         in_scope;
};

__END_DECLS

#endif /* __WMEM_ALLOCATOR_H__ */

