/* wmem_allocator_block.c
 * Wireshark Memory Manager Fast Large-Block Allocator
 *
 * Wireshark - Network traffic analyzer
 * By Gerald Combs <gerald@wireshark.org>
 * Copyright 1998 Gerald Combs
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#ifndef _STDLIB_MEMORY_H
#include "stdlib_memory.h"
#endif /* _STDLIB_MEMORY_H */

#include "wmem_core.h"
#include "wmem_allocator.h"
#include "wmem_allocator_block_fast.h"

/* https://mail.gnome.org/archives/gtk-devel-list/2004-December/msg00091.html
 * The 2*sizeof(size_t) alignment here is borrowed from GNU libc, so it should
 * be good most everywhere. It is more conservative than is needed on some
 * 64-bit platforms, but ia64 does require a 16-byte alignment. The SIMD
 * extensions for x86 and ppc32 would want a larger alignment than this, but
 * we don't need to do better than malloc.
 */
#define WMEM_ALIGN_AMOUNT (2 * sizeof (size_t))
#define WMEM_ALIGN_SIZE(SIZE) ((~(WMEM_ALIGN_AMOUNT-1)) & \
        ((SIZE) + (WMEM_ALIGN_AMOUNT-1)))

#define WMEM_CHUNK_TO_DATA(CHUNK) ((void*)((uintptr_t)(CHUNK) + WMEM_CHUNK_HEADER_SIZE))
#define WMEM_DATA_TO_CHUNK(DATA) ((wmem_block_fast_chunk_t*)((uintptr_t)(DATA) - WMEM_CHUNK_HEADER_SIZE))

#define WMEM_BLOCK_MAX_ALLOC_SIZE (WMEM_BLOCK_SIZE - (WMEM_BLOCK_HEADER_SIZE + WMEM_CHUNK_HEADER_SIZE))

/* When required, allocate more memory from the OS in chunks of this size.
 * 2MB is a pretty arbitrary value - it's big enough that it should last a while
 * and small enough that a mostly-unused one doesn't waste *too* much. It's
 * also a nice power of two, of course. */
#define WMEM_BLOCK_SIZE (2 * 1024 * 1024)

/* Requests of this size or more get memory of their own from the OS, like
 * the ones too big for a block, and free() gives it back. Space in a block
 * is never reused, so a program that allocates and frees large buffers in
 * a loop would otherwise use up the system's memory. */
#define WMEM_BLOCK_FAST_OWN_SIZE (128 * 1024)

/* The header for an entire OS-level 'block' of memory */
typedef struct _wmem_block_fast_hdr {
    struct _wmem_block_fast_hdr *next;

    uintptr_t pos;
} wmem_block_fast_hdr_t;
#define WMEM_BLOCK_HEADER_SIZE WMEM_ALIGN_SIZE(sizeof(wmem_block_fast_hdr_t))

#define JUMBO_MAGIC 0xFFFFFFFF
typedef struct _wmem_block_fast_jumbo {
    struct _wmem_block_fast_jumbo *prev, *next;
    size_t size;
} wmem_block_fast_jumbo_t;
#define WMEM_JUMBO_HEADER_SIZE WMEM_ALIGN_SIZE(sizeof(wmem_block_fast_jumbo_t))

typedef struct {
    size_t size;
    wmem_block_fast_jumbo_t *jumbo;
} wmem_block_fast_chunk_t;
#define WMEM_CHUNK_HEADER_SIZE WMEM_ALIGN_SIZE(sizeof(wmem_block_fast_chunk_t))

typedef struct {
    wmem_block_fast_hdr_t *block_list;
    wmem_block_fast_jumbo_t *jumbo_list;
} wmem_block_fast_allocator_t;

/* Creates a new block, and initializes it. */
static inline void
wmem_block_fast_new_block(wmem_block_fast_allocator_t *allocator) {
    wmem_block_fast_hdr_t *block;

    /* allocate/initialize the new block and add it to the block list */
    block = (wmem_block_fast_hdr_t *) wmem_alloc(NULL, WMEM_BLOCK_SIZE);

#ifdef MEMORY_DEBUG
    D(("[new_block :] Allocated block: 0x%lx\n", block));
#endif

    block->next = allocator->block_list;
    allocator->block_list = block;
    block->pos = (uint32_t)allocator->block_list + WMEM_BLOCK_HEADER_SIZE;
}

/* API */

static void *
wmem_block_fast_alloc(void *private_data, const size_t size, int32_t alignment) {
    wmem_block_fast_allocator_t *allocator = (wmem_block_fast_allocator_t *) private_data;
    wmem_block_fast_chunk_t *chunk;
    size_t real_size;
    uint32_t real_pos;

#ifdef MEMORY_DEBUG
    // D(("[fast_alloc :] size = %ld, alignment = %ld\n", size, alignment));
#endif

    if (size >= WMEM_BLOCK_FAST_OWN_SIZE ||
        size + alignment + WMEM_CHUNK_HEADER_SIZE > WMEM_BLOCK_MAX_ALLOC_SIZE) {
        wmem_block_fast_jumbo_t *block;

        real_size = size + alignment + WMEM_JUMBO_HEADER_SIZE + WMEM_CHUNK_HEADER_SIZE;

        /* allocate/initialize a new block of the necessary size */
        block = (wmem_block_fast_jumbo_t *) wmem_alloc(NULL, real_size);
        if(block == NULL) return 0;

        block->size = real_size;

        block->next = allocator->jumbo_list;
        if (block->next) {
            block->next->prev = block;
        }
        block->prev = NULL;
        allocator->jumbo_list = block;

        void *real_address = (wmem_block_fast_chunk_t *) align_address((uint32_t)block + WMEM_JUMBO_HEADER_SIZE + WMEM_CHUNK_HEADER_SIZE, alignment);
        chunk = WMEM_DATA_TO_CHUNK(real_address);
        chunk->size = size;
        chunk->jumbo = block;

        return WMEM_CHUNK_TO_DATA(chunk);
    }

    if (!allocator->block_list) {
        wmem_block_fast_new_block(allocator);
    }

    uintptr_t original_pos = allocator->block_list->pos;
    uintptr_t doable_pos = align_address((uintptr_t)WMEM_CHUNK_TO_DATA(original_pos), alignment);

    /* Allocate a new block if necessary. */
    if (doable_pos + size > (uintptr_t)(allocator->block_list) + WMEM_BLOCK_SIZE) {
        wmem_block_fast_new_block(allocator);
        doable_pos = align_address((uintptr_t)WMEM_CHUNK_TO_DATA(allocator->block_list->pos), alignment);
    }

    chunk = (wmem_block_fast_chunk_t *) WMEM_DATA_TO_CHUNK(doable_pos);
    /* safe to cast, size smaller than WMEM_BLOCK_MAX_ALLOC_SIZE */
    chunk->size = size;
    chunk->jumbo = NULL;

    // allocator->block_list->pos += real_size;
    allocator->block_list->pos = doable_pos + size;

#ifdef MEMORY_DEBUG
    // D(("[fast_alloc :] new pos: 0x%lx\n", allocator->block_list->pos));
#endif

    /* and return the user's pointer */
    return WMEM_CHUNK_TO_DATA(chunk);
}

static void
wmem_block_fast_free(void *private_data, void *ptr) {
    wmem_block_fast_allocator_t *allocator = (wmem_block_fast_allocator_t *) private_data;
    wmem_block_fast_jumbo_t *block = WMEM_DATA_TO_CHUNK(ptr)->jumbo;

    /* Space in a block is never reused: it goes back with the block in
     * free_all(). A jumbo chunk has memory of its own, given back now. */
    if (block == NULL)
        return;

    if (block->prev) {
        block->prev->next = block->next;
    } else {
        allocator->jumbo_list = block->next;
    }
    if (block->next) {
        block->next->prev = block->prev;
    }
    wmem_free(NULL, block);
}

static size_t
wmem_block_fast_size(void *private_data, const void *ptr) {
    (void) private_data;
    wmem_block_fast_chunk_t *chunk = WMEM_DATA_TO_CHUNK(ptr);
    return chunk->size;
}

static void *
wmem_block_fast_realloc(void *private_data, void *ptr, const size_t size, int32_t alignment) {
    wmem_block_fast_chunk_t *chunk;

    chunk = WMEM_DATA_TO_CHUNK(ptr);
    if (chunk->size >= size) return ptr;

#ifdef MEMORY_DEBUG
    // D(("[fast_realloc :] ptr = 0x%lx, old size = 0x%lx, new size = 0x%lx\n", ptr, chunk->size, size));
#endif

    void *newptr = wmem_block_fast_alloc(private_data, size, alignment);
    if (newptr == NULL) return NULL;
    memcpy(newptr, ptr, chunk->size);

    wmem_block_fast_free(private_data, ptr);
    return newptr;
}

static void
wmem_block_fast_free_all(void *private_data) {
    wmem_block_fast_allocator_t *allocator = (wmem_block_fast_allocator_t *) private_data;
    wmem_block_fast_hdr_t *cur, *nxt;
    wmem_block_fast_jumbo_t *cur_jum, *nxt_jum;

#ifdef MEMORY_DEBUG
    size_t freed_amount = 0;
#endif

    /* iterate through the blocks, freeing all but the first and reinitializing
     * that one */
    cur = allocator->block_list;

    if (cur) {
        cur->pos = (uint32_t)cur + WMEM_BLOCK_HEADER_SIZE;
        nxt = cur->next;
        cur->next = NULL;
        allocator->block_list = cur;
        cur = nxt;
    }

    while (cur) {
        nxt = cur->next;
        wmem_free(NULL, cur);
        cur = nxt;
#ifdef MEMORY_DEBUG
        freed_amount += WMEM_BLOCK_SIZE;
#endif
    }

    /* now do the jumbo blocks, freeing all of them */
    cur_jum = allocator->jumbo_list;
    while (cur_jum) {
#ifdef MEMORY_DEBUG
        freed_amount += cur_jum->size;
#endif
        nxt_jum = cur_jum->next;
        wmem_free(NULL, cur_jum);
        cur_jum = nxt_jum;
    }
    allocator->jumbo_list = NULL;

#ifdef MEMORY_DEBUG
    D(("[fast_free_all :] Freed memory in total : %ld\n", freed_amount));
#endif
}

static void
wmem_block_fast_gc(void *private_data) {
    (void) (private_data);
    /* No-op */
}

/* Print the OS blocks and jumbo allocations on the serial port. The fast
 * allocator keeps no per-chunk metadata that would allow walking individual
 * allocations (space freed inside a block is not reused and chunks are
 * packed with variable alignment padding), so only per-block usage can be
 * reported. Called
 * through wmem_dump_allocator() with the memory lock held. */
static void
wmem_block_fast_dump(void *private_data) {
    wmem_block_fast_allocator_t *allocator = (wmem_block_fast_allocator_t *) private_data;
    wmem_block_fast_hdr_t *block;
    wmem_block_fast_jumbo_t *jumbo;
    uint32_t n_blocks = 0, n_jumbo = 0;
    uint64_t used_bytes = 0, jumbo_bytes = 0;

    for (block = allocator->block_list; block != NULL; block = block->next) {
        uintptr_t used = block->pos - ((uintptr_t) block + WMEM_BLOCK_HEADER_SIZE);

        n_blocks++;
        used_bytes += used;

        DebugPrintF("[clib4 dump] block %3lu @0x%08lx (%lu bytes): %lu bytes handed out\n",
                    (unsigned long) n_blocks,
                    (unsigned long) (uintptr_t) block,
                    (unsigned long) WMEM_BLOCK_SIZE,
                    (unsigned long) used);
    }

    for (jumbo = allocator->jumbo_list; jumbo != NULL; jumbo = jumbo->next) {
        n_jumbo++;
        jumbo_bytes += jumbo->size;

        DebugPrintF("[clib4 dump] jumbo %3lu @0x%08lx: %lu bytes\n",
                    (unsigned long) n_jumbo,
                    (unsigned long) (uintptr_t) jumbo,
                    (unsigned long) jumbo->size);
    }

    DebugPrintF("[clib4 dump] block_fast allocator summary: %lu OS blocks (%lu bytes handed out), %lu jumbo (%lu bytes)\n",
                (unsigned long) n_blocks, (unsigned long) used_bytes,
                (unsigned long) n_jumbo, (unsigned long) jumbo_bytes);
    DebugPrintF("[clib4 dump] note: block_fast reuses nothing inside a block, per-allocation walk not possible\n");
}

/* For mallinfo2(), with the memory lock held. */
static void
wmem_block_fast_info(void *private_data, struct mallinfo2 *info) {
    wmem_block_fast_allocator_t *allocator = (wmem_block_fast_allocator_t *) private_data;
    wmem_block_fast_hdr_t *block;
    wmem_block_fast_jumbo_t *jumbo;

    /* Nothing inside a block is used again, so only its end is free. */
    for (block = allocator->block_list; block != NULL; block = block->next) {
        size_t taken = block->pos - (uintptr_t) block;

        info->arena += WMEM_BLOCK_SIZE;
        if (taken < WMEM_BLOCK_SIZE) {
            info->ordblks++;
            info->fordblks += WMEM_BLOCK_SIZE - taken;
        }
    }
    for (jumbo = allocator->jumbo_list; jumbo != NULL; jumbo = jumbo->next) {
        info->hblks++;
        info->hblkhd += jumbo->size;
    }
    info->uordblks = info->arena - info->fordblks;
}

static void
wmem_block_fast_allocator_cleanup(void *private_data) {
    wmem_block_fast_allocator_t *allocator = (wmem_block_fast_allocator_t *) private_data;

    /* wmem guarantees that free_all() is called directly before this, so
     * simply free the first block */
    wmem_free(NULL, allocator->block_list);

    /* then just free the allocator structs */
    wmem_free(NULL, private_data);
}

void
wmem_block_fast_allocator_init(wmem_allocator_t *allocator) {
    wmem_block_fast_allocator_t *block_allocator;

    D(("block fast init"));
    block_allocator = wmem_new(NULL, wmem_block_fast_allocator_t);

    allocator->walloc = &wmem_block_fast_alloc;
    allocator->wrealloc = &wmem_block_fast_realloc;
    allocator->wfree = &wmem_block_fast_free;
    allocator->wsize = &wmem_block_fast_size;

    allocator->free_all = &wmem_block_fast_free_all;
    allocator->gc = &wmem_block_fast_gc;
    allocator->cleanup = &wmem_block_fast_allocator_cleanup;
    allocator->dump = &wmem_block_fast_dump;
    allocator->info = &wmem_block_fast_info;

    allocator->private_data = (void *) block_allocator;

    block_allocator->block_list = NULL;
    block_allocator->jumbo_list = NULL;
}

/*
 * Editor modelines  -  https://www.wireshark.org/tools/modelines.html
 *
 * Local variables:
 * c-basic-offset: 4
 * tab-width: 8
 * indent-tabs-mode: nil
 * End:
 *
 * vi: set shiftwidth=4 tabstop=8 expandtab:
 * :indentSize=4:tabSize=8:noTabs=true:
 */
