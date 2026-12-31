/* wmem_allocator_block.c
 * Wireshark Memory Manager Large-Block Allocator (version 3)
 * Copyright 2013, Evan Huus <eapache@gmail.com>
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
#include "wmem_allocator_block.h"

/* This has turned into a very interesting exercise in algorithms and data
 * structures.
 *
 * HISTORY
 *
 * Version 1 of this allocator was embedded in the original emem framework. It
 * didn't have to handle realloc or free, so it was very simple: it just grabbed
 * a block from the OS and served allocations sequentially out of that until it
 * ran out, then allocated a new block. The old block was never revisited, so
 * it generally had a bit of wasted space at the end, but the waste was
 * small enough that it was simply ignored. This allocator provided very fast
 * constant-time allocation for any request that didn't require a new block from
 * the OS, and that cost could be amortized away.
 *
 * Version 2 of this allocator was prompted by the need to support realloc and
 * free in wmem. The original version simply didn't save enough metadata to do
 * this, so I added a layer on top to make it possible. The primary principle
 * was the same (allocate sequentially out of big blocks) with a bit of extra
 * magic. Allocations were still fast constant-time, and frees were as well.
 * Large parts of that design are still present in this one, but for more
 * details see older versions of this file from git or svn.
 *
 * Version 3 of this allocator was written to address some issues that
 * eventually showed up with version 2 under real-world usage. Specifically,
 * version 2 dealt very poorly with memory fragmentation, almost never reusing
 * freed blocks and choosing to just keep allocating from the master block
 * instead. This led to particularly poor behaviour under the tick-tock loads
 * (alloc/free/alloc/free or alloc/alloc/free/alloc/alloc/free/ or ...) that
 * showed up in a couple of different protocol dissectors (TCP, Kafka).
 *
 * BLOCKS AND CHUNKS
 *
 * As in previous versions, allocations typically happen sequentially out of
 * large OS-level blocks. Each block has a short embedded header used to
 * maintain a doubly-linked list of all blocks (used or not) currently owned by
 * the allocator. Each block is divided into chunks, which represent allocations
 * and free sections (a block is initialized with one large, free, chunk). Each
 * chunk is prefixed with a wmem_block_chunk_t structure, which is a short
 * metadata header (8 bytes, regardless of 32 or 64-bit architecture unless
 * alignment requires it to be padded) that contains the length of the chunk,
 * the length of the previous chunk, a flag marking the chunk as free or used,
 * and a flag marking the last chunk in a block. This serves to implement an
 * inline sequential doubly-linked list of all the chunks in each block. A block
 * with three chunks might look something like this:
 *
 *          0                    _________________________
 *          ^      ___________  /        ______________   \       __________
 * ||---||--|-----/-----------||--------/--------------||--\-----/----------||
 * ||hdr|| prv | len |  body  || prv | len |   body    || prv | len | body  ||
 * ||---||--------------------||--/--------------------||-------------------||
 *        \______________________/
 *
 *
 * When allocating, a free chunk is found (more on that later) and split into
 * two chunks: the first of the requested size and the second containing any
 * remaining free. The first is marked used and returned to the caller.
 *
 * When freeing, the chunk in question is marked as free. Its neighbouring
 * chunks are then checked; if either of them are free, the consecutive free
 * chunks are merged into a single larger free chunk. Induction can show that
 * applying this operation consistently prevents us ever having consecutive
 * free chunks.
 *
 * Free chunks (because they are not being used for anything else) each store an
 * additional pair of pointers (see the wmem_block_free_t structure) that form
 * the backbone of the data structures used to track free chunks.
 *
 * MASTER AND RECYCLER
 *
 * The extra pair of pointers in free chunks are used to build two doubly-linked
 * lists: the master and the recycler. The recycler is circular, the master is
 * a stack.
 *
 * The master stack is only populated by chunks from new OS-level blocks,
 * so every chunk in this list is guaranteed to be able to serve any allocation
 * request (the allocator will not serve requests larger than its block size).
 * The chunk at the head of the master list shrinks as it serves requests. When
 * it is too small to serve the current request, it is popped and inserted into
 * the recycler. If the master list is empty, a new OS-level block is allocated,
 * and its chunk is pushed onto the master stack.
 *
 * The recycler is populated by 'leftovers' from the master, as well as any
 * chunks that were returned to the allocator via a call to free(). Although the
 * recycler is circular, we will refer to the element referenced from the
 * allocator as the 'head' of the list for convenience. The primary operation on
 * the recycler is called cycling it. In this operation, the head is compared
 * with its clockwise neighbour. If the neighbour is as large or larger, it
 * becomes the head (the list rotates counter-clockwise). If the neighbour is
 * smaller, then it is removed from its location and inserted as the counter-
 * clockwise neighbour of the head (the list still rotates counter-clockwise,
 * but the head element is held fixed while the rest of the list spins). This
 * operation has the following properties:
 *  - fast constant time
 *  - once the largest chunk is at the head, it remains at the head
 *  - more iterations increases the probability that the largest chunk will be
 *    the head (for a list with n items, n iterations guarantees that the
 *    largest chunk will be the head).
 *
 * ALLOCATING
 *
 * When an allocation request is received, the allocator first attempts to
 * satisfy it with the chunk at the head of the recycler. If that does not
 * succeed, the request is satisfied by the master list instead. Regardless of
 * which chunk satisfied the request, the recycler is always cycled.
 */

/* https://mail.gnome.org/archives/gtk-devel-list/2004-December/msg00091.html
 * The 2*sizeof(size_t) alignment here is borrowed from GNU libc, so it should
 * be good most everywhere. It is more conservative than is needed on some
 * 64-bit platforms, but ia64 does require a 16-byte alignment. The SIMD
 * extensions for x86 and ppc32 would want a larger alignment than this, but
 * we don't need to do better than malloc.
 */

// On amiga we will implement this with true flexible alignment.

#define WMEM_ALIGN_AMOUNT (4 * sizeof (size_t))
#define WMEM_ALIGN_SIZE(SIZE) ((~(WMEM_ALIGN_AMOUNT-1)) & \
        ((SIZE) + (WMEM_ALIGN_AMOUNT-1)))

/* When required, allocate more memory from the OS in chunks of this size.
 * 8MB is a pretty arbitrary value - it's big enough that it should last a while
 * and small enough that a mostly-unused one doesn't waste *too* much. It's
 * also a nice power of two, of course.
 *
 * On ARiAOS4 a program closed from outside keeps the blocks of its heap that anything
 * still names, each whole, so the size of a block is what such a program can cost:
 * 256 KB lasts a small program its whole run and keeps that cost small. A request
 * that does not fit in one block gets a jumbo block of its own size. */
#ifdef ARIAOS4
#define WMEM_BLOCK_SIZE (256 * 1024)
#else
#define WMEM_BLOCK_SIZE (8 * 1024 * 1024)
#endif

/* The header for an entire OS-level 'block' of memory */
typedef struct _wmem_block_hdr_t {
    struct _wmem_block_hdr_t *prev, *next;
} wmem_block_hdr_t;

/* The header for a single 'chunk' of memory as returned from alloc/realloc.
 * The 'jumbo' flag indicates an allocation larger than a normal-sized block
 * would be capable of serving. If this is set, it is the only chunk in the
 * block and the other chunk header fields are irrelevant.
 */
typedef struct _wmem_block_chunk_t {
    uint32_t prev;

    /* flags */
    uint32_t last: 1;
    uint32_t used: 1;
    uint32_t jumbo: 1;

    uint32_t len: 29;
} wmem_block_chunk_t;

/* Handy macros for navigating the chunks in a block as if they were a
 * doubly-linked list. */
#define WMEM_CHUNK_PREV(CHUNK) ((CHUNK)->prev \
        ? ((wmem_block_chunk_t*)(((uint8_t*)(CHUNK)) - (CHUNK)->prev)) \
        : NULL)

#define WMEM_CHUNK_NEXT(CHUNK) ((CHUNK)->last \
        ? NULL \
        : ((wmem_block_chunk_t*)(((uint8_t*)(CHUNK)) + (CHUNK)->len)))

#define WMEM_CHUNK_HEADER_SIZE WMEM_ALIGN_SIZE(sizeof(wmem_block_chunk_t))

// #define WMEM_BLOCK_MAX_ALLOC_SIZE (WMEM_BLOCK_SIZE - \
//         (WMEM_BLOCK_HEADER_SIZE + WMEM_CHUNK_HEADER_SIZE))

/* other handy chunk macros */
#define WMEM_DATA_TO_PRE(DATA)    ((wmem_block_pre_t *)((uintptr_t)(DATA) - sizeof(wmem_block_pre_t)))
#define WMEM_DATA_TO_CHUNK(DATA) (WMEM_DATA_TO_PRE(DATA))->chunk
#define WMEM_CHUNK_DATA_LEN(CHUNK) ((CHUNK)->len - WMEM_CHUNK_HEADER_SIZE)

/* some handy block macros */
#define WMEM_BLOCK_HEADER_SIZE WMEM_ALIGN_SIZE(sizeof(wmem_block_hdr_t))
#define WMEM_BLOCK_TO_CHUNK(BLOCK) ((wmem_block_chunk_t*)((uint8_t*)(BLOCK) + WMEM_BLOCK_HEADER_SIZE))
#define WMEM_CHUNK_TO_BLOCK(CHUNK) ((wmem_block_hdr_t*)((uint8_t*)(CHUNK) - WMEM_BLOCK_HEADER_SIZE))

/* This is what the 'data' section of a chunk contains if it is free. */
typedef struct _wmem_block_free_t {
    wmem_block_chunk_t *prev, *next;
} wmem_block_free_t;

/* Handy macro for accessing the free-header of a chunk */
#define WMEM_GET_FREE(CHUNK) ((wmem_block_free_t*)((uintptr_t)(CHUNK) + WMEM_CHUNK_HEADER_SIZE))

typedef struct _wmem_block_pre_t {
    wmem_block_chunk_t *chunk;
} wmem_block_pre_t;

#ifdef ARIAOS4
/* The OS blocks, apart from the list inside them: a program closed from outside is read from here. */
typedef struct _wmem_os_block_t {
    void   *addr;
    size_t  size;
} wmem_os_block_t;
#endif

typedef struct _wmem_block_allocator_t {
    wmem_block_hdr_t *block_list;
    wmem_block_chunk_t *master_head;
    wmem_block_chunk_t *recycler_head;
#ifdef ARIAOS4
    uint32_t os_count;
    bool os_lost;                   /* one had no room, and the table no longer names them all */
    wmem_os_block_t os_blocks[WMEM_OS_BLOCKS];
#endif
    /* Every block of block_list again, sorted by address, so that free() and
     * realloc() can tell their own chunks by a binary search instead of a
     * walk of the whole list. Should it fail to grow, sorted_lost is set
     * and the ownership test goes back to walking block_list. */
    wmem_block_hdr_t **sorted;
    uint32_t sorted_count;
    uint32_t sorted_size;
    bool sorted_lost;
    /* The last block that free() left empty and kept. A block that becomes
     * empty is given back to the OS only while this one is still empty, so
     * that an allocate/free loop at the end of a full block reuses a block
     * instead of getting and releasing one on every turn. */
    wmem_block_hdr_t *spare;
} wmem_block_allocator_t;

#ifdef ARIAOS4
static void
wmem_block_os_add(wmem_block_allocator_t *allocator, void *addr, size_t size) {
    if (allocator->os_count >= WMEM_OS_BLOCKS) {
        allocator->os_lost = true;
        return;
    }
    allocator->os_blocks[allocator->os_count].addr = addr;
    allocator->os_blocks[allocator->os_count].size = size;
    allocator->os_count++;
}

static void
wmem_block_os_remove(wmem_block_allocator_t *allocator, void *addr) {
    uint32_t i;

    for (i = 0; i < allocator->os_count; i++)
        if (allocator->os_blocks[i].addr == addr) {
            allocator->os_blocks[i] = allocator->os_blocks[--allocator->os_count];
            return;
        }
}
#else
#define wmem_block_os_add(allocator, addr, size) ((void) 0)
#define wmem_block_os_remove(allocator, addr) ((void) 0)
#endif

/* Index of the first sorted block above 'addr'. */
static uint32_t
wmem_block_sorted_upper(const wmem_block_allocator_t *allocator, uintptr_t addr) {
    uint32_t lo = 0, hi = allocator->sorted_count;

    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;

        if ((uintptr_t) allocator->sorted[mid] <= addr)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

static void
wmem_block_sorted_insert(wmem_block_allocator_t *allocator, wmem_block_hdr_t *block) {
    uint32_t at;

    if (allocator->sorted_lost)
        return;
    if (allocator->sorted_count == allocator->sorted_size) {
        uint32_t size = allocator->sorted_size ? allocator->sorted_size * 2 : 64;
        wmem_block_hdr_t **grown = (wmem_block_hdr_t **) wmem_alloc(NULL, size * sizeof(*grown));

        if (grown == NULL) {
            allocator->sorted_lost = true;
            return;
        }
        if (allocator->sorted != NULL) {
            memcpy(grown, allocator->sorted, allocator->sorted_count * sizeof(*grown));
            wmem_free(NULL, allocator->sorted);
        }
        allocator->sorted = grown;
        allocator->sorted_size = size;
    }
    at = wmem_block_sorted_upper(allocator, (uintptr_t) block);
    memmove(&allocator->sorted[at + 1], &allocator->sorted[at],
            (allocator->sorted_count - at) * sizeof(*allocator->sorted));
    allocator->sorted[at] = block;
    allocator->sorted_count++;
}

static void
wmem_block_sorted_remove(wmem_block_allocator_t *allocator, wmem_block_hdr_t *block) {
    uint32_t at;

    if (allocator->sorted_lost)
        return;
    at = wmem_block_sorted_upper(allocator, (uintptr_t) block);
    if (at == 0 || allocator->sorted[at - 1] != block)
        return;
    at--;
    memmove(&allocator->sorted[at], &allocator->sorted[at + 1],
            (allocator->sorted_count - at - 1) * sizeof(*allocator->sorted));
    allocator->sorted_count--;
}

/* DEBUG AND TEST */
static int
wmem_block_verify_block(wmem_block_hdr_t *block) {
    int total_free_space = 0;
    uint32_t total_len;
    wmem_block_chunk_t *chunk;

    chunk = WMEM_BLOCK_TO_CHUNK(block);
    total_len = WMEM_BLOCK_HEADER_SIZE;

    if (chunk->jumbo) {
        /* We can tell nothing else about jumbo chunks except that they are
         * always used. */
        return 0;
    }

    assert(chunk->prev == 0);

    do {
        total_len += chunk->len;

        assert(chunk->len >= WMEM_CHUNK_HEADER_SIZE);
        assert(!chunk->jumbo);

        if (WMEM_CHUNK_NEXT(chunk)) {
            assert(chunk->len == WMEM_CHUNK_NEXT(chunk)->prev);
        }

        if (!chunk->used &&
            WMEM_CHUNK_DATA_LEN(chunk) >= sizeof(wmem_block_free_t)) {

            total_free_space += chunk->len;

            if (!chunk->last) {
                assert(WMEM_GET_FREE(chunk)->next);
                assert(WMEM_GET_FREE(chunk)->prev);
            }
        }

        chunk = WMEM_CHUNK_NEXT(chunk);
    } while (chunk);

    assert(total_len == WMEM_BLOCK_SIZE);

    return total_free_space;
}

static int
wmem_block_verify_master_list(wmem_block_allocator_t *allocator) {
    wmem_block_chunk_t *cur;
    wmem_block_free_t *cur_free;
    int free_space = 0;

    cur = allocator->master_head;
    if (!cur) {
        return 0;
    }

    assert(WMEM_GET_FREE(cur)->prev == NULL);

    while (cur) {
        free_space += cur->len;

        cur_free = WMEM_GET_FREE(cur);

        assert(!cur->used);

        if (cur_free->next) {
            assert(WMEM_GET_FREE(cur_free->next)->prev == cur);
        }

        if (cur != allocator->master_head) {
            assert(cur->len == WMEM_BLOCK_SIZE);
        }

        cur = cur_free->next;
    }

    return free_space;
}

static int
wmem_block_verify_recycler(wmem_block_allocator_t *allocator) {
    wmem_block_chunk_t *cur;
    wmem_block_free_t *cur_free;
    int free_space = 0;

    cur = allocator->recycler_head;
    if (!cur) {
        return 0;
    }

    do {
        free_space += cur->len;

        cur_free = WMEM_GET_FREE(cur);

        assert(!cur->used);

        assert(cur_free->prev);
        assert(cur_free->next);

        assert(WMEM_GET_FREE(cur_free->prev)->next == cur);
        assert(WMEM_GET_FREE(cur_free->next)->prev == cur);

        cur = cur_free->next;
    } while (cur != allocator->recycler_head);

    return free_space;
}

void
wmem_block_verify(wmem_allocator_t *allocator) {
    wmem_block_hdr_t *cur;
    wmem_block_allocator_t *private_allocator;
    int master_free, recycler_free, chunk_free = 0;
    (void) (recycler_free);
    (void) (master_free);

    /* Normally it would be bad for an allocator helper function to depend
     * on receiving the right type of allocator, but this is for testing only
     * and is not part of any real API. */
    assert(allocator->type == WMEM_ALLOCATOR_BLOCK);

    private_allocator = (wmem_block_allocator_t *) allocator->private_data;

    if (private_allocator->block_list == NULL) {
        assert(!private_allocator->master_head);
        assert(!private_allocator->recycler_head);
        return;
    }

    master_free = wmem_block_verify_master_list(private_allocator);
    recycler_free = wmem_block_verify_recycler(private_allocator);

    cur = private_allocator->block_list;
    assert(cur->prev == NULL);
    while (cur) {
        if (cur->next) {
            assert(cur->next->prev == cur);
        }
        chunk_free += wmem_block_verify_block(cur);
        cur = cur->next;
    }

    assert(chunk_free == master_free + recycler_free);
}

/* MASTER/RECYCLER HELPERS */

/* Cycles the recycler. See the design notes at the top of this file for more
 * details. */
static void
wmem_block_cycle_recycler(wmem_block_allocator_t *allocator) {
    wmem_block_chunk_t *chunk;
    wmem_block_free_t *free_chunk;

    chunk = allocator->recycler_head;

    if (chunk == NULL) {
        return;
    }

    free_chunk = WMEM_GET_FREE(chunk);

    if (free_chunk->next->len < chunk->len) {
        /* Hold the current head fixed during rotation. */
        WMEM_GET_FREE(free_chunk->next)->prev = free_chunk->prev;
        WMEM_GET_FREE(free_chunk->prev)->next = free_chunk->next;

        free_chunk->prev = free_chunk->next;
        free_chunk->next = WMEM_GET_FREE(free_chunk->next)->next;

        WMEM_GET_FREE(free_chunk->next)->prev = chunk;
        WMEM_GET_FREE(free_chunk->prev)->next = chunk;
    } else {
        /* Just rotate everything. */
        allocator->recycler_head = free_chunk->next;
    }
}

/* Adds a chunk from the recycler. */
static void
wmem_block_add_to_recycler(wmem_block_allocator_t *allocator,
                           wmem_block_chunk_t *chunk) {
    wmem_block_free_t *free_chunk;

    if (WMEM_CHUNK_DATA_LEN(chunk) < sizeof(wmem_block_free_t)) {
        return;
    }

    free_chunk = WMEM_GET_FREE(chunk);

    if (!allocator->recycler_head) {
        /* First one */
        free_chunk->next = chunk;
        free_chunk->prev = chunk;
        allocator->recycler_head = chunk;
    } else {
        free_chunk->next = allocator->recycler_head;
        free_chunk->prev = WMEM_GET_FREE(allocator->recycler_head)->prev;

        WMEM_GET_FREE(free_chunk->next)->prev = chunk;
        WMEM_GET_FREE(free_chunk->prev)->next = chunk;

        if (chunk->len > allocator->recycler_head->len) {
            allocator->recycler_head = chunk;
        }
    }
}

/* Removes a chunk from the recycler. */
static void
wmem_block_remove_from_recycler(wmem_block_allocator_t *allocator,
                                wmem_block_chunk_t *chunk) {
    wmem_block_free_t *free_chunk;

    free_chunk = WMEM_GET_FREE(chunk);

    /* Defensive guard: recycler entries are circular and must have both links.
     * If not, the chunk does not belong to this recycler (or metadata is
     * corrupted), so skip unlinking to avoid NULL dereference. */
    if (!allocator->recycler_head || free_chunk->prev == NULL || free_chunk->next == NULL) {
        return;
    }

    if (free_chunk->prev == chunk && free_chunk->next == chunk) {
        /* Only one item in recycler, just empty it. */
        allocator->recycler_head = NULL;
    } else {
        /* Two or more items, usual doubly-linked-list removal. It's circular
         * so we don't need to worry about null-checking anything, which is
         * nice. */
        WMEM_GET_FREE(free_chunk->prev)->next = free_chunk->next;
        WMEM_GET_FREE(free_chunk->next)->prev = free_chunk->prev;
        if (allocator->recycler_head == chunk) {
            allocator->recycler_head = free_chunk->next;
        }
    }
}

/* Does this block of ours hold chunk? A jumbo block holds only its first. */
static bool
wmem_block_holds_chunk(wmem_block_hdr_t *block, wmem_block_chunk_t *chunk) {
    wmem_block_chunk_t *first = WMEM_BLOCK_TO_CHUNK(block);
    uint8_t *cur = (uint8_t *) chunk;

    if (first->jumbo)
        return chunk == first;
    return cur >= (uint8_t *) first && cur < ((uint8_t *) block) + WMEM_BLOCK_SIZE;
}

/* Returns true if chunk belongs to one of this allocator's OS blocks. Called
 * on every free and realloc: the block is found by address in the sorted
 * table, not by walking a list that grows with the heap (with a few hundred
 * blocks that walk was most of a busy program's time). */
static bool
wmem_block_owns_chunk(wmem_block_allocator_t *allocator,
                      wmem_block_chunk_t *chunk) {
    wmem_block_hdr_t *block;

    if (!allocator->sorted_lost) {
        uint32_t at = wmem_block_sorted_upper(allocator, (uintptr_t) chunk);

        return at != 0 && wmem_block_holds_chunk(allocator->sorted[at - 1], chunk);
    }

    for (block = allocator->block_list; block != NULL; block = block->next) {
        wmem_block_chunk_t *first = WMEM_BLOCK_TO_CHUNK(block);

        if (first->jumbo) {
            if (chunk == first) {
                return true;
            }
        } else {
            uint8_t *start = (uint8_t *) first;
            uint8_t *end = ((uint8_t *) block) + WMEM_BLOCK_SIZE;
            uint8_t *cur = (uint8_t *) chunk;

            if (cur >= start && cur < end) {
                return true;
            }
        }
    }

    return false;
}

/* Pushes a chunk onto the master stack. */
static void
wmem_block_push_master(wmem_block_allocator_t *allocator,
                       wmem_block_chunk_t *chunk) {
    wmem_block_free_t *free_chunk;

    free_chunk = WMEM_GET_FREE(chunk);
    free_chunk->prev = NULL;
    free_chunk->next = allocator->master_head;
    if (free_chunk->next) {
        WMEM_GET_FREE(free_chunk->next)->prev = chunk;
    }
    allocator->master_head = chunk;
}

/* Removes the top chunk from the master stack. */
static void
wmem_block_pop_master(wmem_block_allocator_t *allocator) {
    wmem_block_chunk_t *chunk;
    wmem_block_free_t *free_chunk;

    chunk = allocator->master_head;

    assert(chunk);

    free_chunk = WMEM_GET_FREE(chunk);

    allocator->master_head = free_chunk->next;
    if (free_chunk->next) {
        WMEM_GET_FREE(free_chunk->next)->prev = NULL;
    }
}

/* CHUNK HELPERS */

/* Takes a free chunk and checks the chunks to its immediate right and left in
 * the block. If they are also free, the contiguous free chunks are merged into
 * a single free chunk. The resulting chunk ends up in either the master list or
 * the recycler, depending on where the merged chunks were originally.
 */
static wmem_block_chunk_t *
wmem_block_merge_free(wmem_block_allocator_t *allocator,
                      wmem_block_chunk_t *chunk) {
    wmem_block_chunk_t *tmp;
    wmem_block_chunk_t *left_free = NULL;
    wmem_block_chunk_t *right_free = NULL;

    /* Check the chunk to our right. If it is free, merge it into our current
     * chunk. If it is big enough to hold a free-header, save it for later (we
     * need to know about the left chunk before we decide what goes where). */
    tmp = WMEM_CHUNK_NEXT(chunk);
    if (tmp && !tmp->used) {
        if (WMEM_CHUNK_DATA_LEN(tmp) >= sizeof(wmem_block_free_t)) {
            right_free = tmp;
        }
        chunk->len += tmp->len;
        chunk->last = tmp->last;
    }

    /* Check the chunk to our left. If it is free, merge our current chunk into
     * it (thus chunk = tmp). As before, save it if it has enough space to
     * hold a free-header. */
    tmp = WMEM_CHUNK_PREV(chunk);
    if (tmp && !tmp->used) {
        if (WMEM_CHUNK_DATA_LEN(tmp) >= sizeof(wmem_block_free_t)) {
            left_free = tmp;
        }
        tmp->len += chunk->len;
        tmp->last = chunk->last;
        chunk = tmp;
    }

#ifdef MEMORY_DEBUG
    D(("[merge_free :] chunk : 0x%lx, left_free : 0x%lx, right_free : 0x%lx\n", chunk, left_free, right_free));
#endif

    /* The length of our chunk may have changed. If we have a chunk following,
     * update its 'prev' count. */
    if (!chunk->last) {
        WMEM_CHUNK_NEXT(chunk)->prev = chunk->len;
    }

    /* Now that the chunk headers are merged and consistent, we need to figure
     * out what goes where in which free list. */
    if (right_free && right_free == allocator->master_head) {
        /* If we merged right, and that chunk was the head of the master list,
         * then we leave the resulting chunk at the head of the master list. */
        wmem_block_free_t *moved;
        if (left_free) {
            wmem_block_remove_from_recycler(allocator, left_free);
        }
        moved = WMEM_GET_FREE(chunk);
        moved->prev = NULL;
        moved->next = WMEM_GET_FREE(right_free)->next;
        allocator->master_head = chunk;
        if (moved->next) {
            WMEM_GET_FREE(moved->next)->prev = chunk;
        }
    } else {
        /* Otherwise, we remove the right-merged chunk (if there was one) from
         * the recycler. Then, if we merged left we have nothing to do, since
         * that recycler entry is still valid. If not, we add the chunk. */
        if (right_free) {
            wmem_block_remove_from_recycler(allocator, right_free);
        }
        if (!left_free) {
            wmem_block_add_to_recycler(allocator, chunk);
        }
    }

    return chunk;
}

/* Takes an unused chunk and a size, and splits it into two chunks if possible.
 * The first chunk (at the same address as the input chunk) is guaranteed to
 * hold at least `size` bytes of data, and to not be in either the master or
 * recycler lists.
 *
 * The second chunk gets whatever data is left over. It is marked unused and
 * replaces the input chunk in whichever list it originally inhabited. */
static void
wmem_block_split_free_chunk(wmem_block_allocator_t *allocator,
                            wmem_block_chunk_t *chunk,
                            const size_t size, size_t alignment) {
    wmem_block_chunk_t *extra;
    wmem_block_free_t *old_blk, *new_blk;
    size_t aligned_size, available;
    bool last;

    aligned_size = WMEM_CHUNK_HEADER_SIZE + alignment + sizeof(wmem_block_pre_t) + size;
    aligned_size = WMEM_ALIGN_SIZE(aligned_size);

    if (chunk->len < aligned_size + WMEM_CHUNK_HEADER_SIZE + sizeof(wmem_block_free_t)) {
        /* If the available space is not enought to store all of
         * (hdr + requested size + alignment padding + hdr + free-header) then
         * just remove the current chunk from the free list and return, since we
         * can't usefully split it. */
        if (chunk == allocator->master_head) {
            wmem_block_pop_master(allocator);
        } else if (WMEM_CHUNK_DATA_LEN(chunk) >= sizeof(wmem_block_free_t)) {
            wmem_block_remove_from_recycler(allocator, chunk);
        }
        return;
    }

    /* preserve a few values from chunk that we'll need to manipulate */
    last = chunk->last;
    available = chunk->len - aligned_size;


    /* set new values for chunk */
    chunk->len = (uint32_t) aligned_size;
    chunk->last = false;

    /* with chunk's values set, we can use the standard macro to calculate
     * the location and size of the new free chunk */
    extra = WMEM_CHUNK_NEXT(chunk);

#ifdef MEMORY_DEBUG
    D(("[split_free :] chunk : 0x%lx, extra : 0x%lx, aligned_size : 0x%lx, available : 0x%lx, alignment : %ld\n", chunk, extra, aligned_size, available, alignment));
#endif

    /* Now we move the free chunk's address without changing its location
     * in whichever list it is in.
     *
     * Note that the new chunk header 'extra' may overlap the old free header,
     * so we have to copy the free header before we write anything to extra.
     */
    old_blk = WMEM_GET_FREE(chunk);
    new_blk = WMEM_GET_FREE(extra);

    if (allocator->master_head == chunk) {
        new_blk->prev = old_blk->prev;
        new_blk->next = old_blk->next;

        if (old_blk->next) {
            WMEM_GET_FREE(old_blk->next)->prev = extra;
        }

        allocator->master_head = extra;
    } else {
        if (old_blk->prev == chunk) {
            new_blk->prev = extra;
            new_blk->next = extra;
        } else {
            new_blk->prev = old_blk->prev;
            new_blk->next = old_blk->next;

            WMEM_GET_FREE(old_blk->prev)->next = extra;
            WMEM_GET_FREE(old_blk->next)->prev = extra;
        }

        if (allocator->recycler_head == chunk) {
            allocator->recycler_head = extra;
        }
    }

    /* Now that we've copied over the free-list stuff (which may have overlapped
     * with our new chunk header) we can safely write our new chunk header. */
    extra->len = (uint32_t) available;
    extra->last = last;
    extra->prev = chunk->len;
    extra->used = false;
    extra->jumbo = false;

    /* Correctly update the following chunk's back-pointer */
    if (!last) {
        WMEM_CHUNK_NEXT(extra)->prev = extra->len;
    }
}

/* Takes a used chunk and a size, and splits it into two chunks if possible.
 * The first chunk can hold at least `size` bytes of data, while the second gets
 * whatever's left over. The second is marked as unused and is added to the
 * recycler. */
static void
wmem_block_split_used_chunk(wmem_block_allocator_t *allocator,
                            void *data,
                            const size_t size, const size_t alignment) {
    wmem_block_chunk_t *extra;
    size_t aligned_size, available;
    bool last;

#ifdef MEMORY_DEBUG
    D(("[split_used :] data : 0x%lx\n", data));
#endif

    aligned_size = size + ((uintptr_t)data - (uintptr_t)WMEM_DATA_TO_CHUNK(data));
    aligned_size = WMEM_ALIGN_SIZE(aligned_size);

    wmem_block_chunk_t *chunk = WMEM_DATA_TO_CHUNK(data);

    if (aligned_size + sizeof(wmem_block_chunk_t) > chunk->len) {
        /* in this case we don't have enough space to really split it, so
         * it's basically a no-op */
        return;
    }
    /* otherwise, we have room to split it, though the remaining free chunk
     * may still not be usefully large */

    /* preserve a few values from chunk that we'll need to manipulate */
    last        = chunk->last;
    available   = chunk->len - aligned_size;

    /* set new values for chunk */
    chunk->len = (uint32_t) aligned_size;
    chunk->last = false;

    /* with chunk's values set, we can use the standard macro to calculate
     * the location and size of the new free chunk */
    extra = WMEM_CHUNK_NEXT(chunk);

    /* set the new values for the chunk */
    extra->len = (uint32_t) available;
    extra->last = last;
    extra->prev = chunk->len;
    extra->used = false;
    extra->jumbo = false;

    /* Correctly update the following chunk's back-pointer */
    if (!last) {
        WMEM_CHUNK_NEXT(extra)->prev = extra->len;
    }

    /* Merge it to its right if possible (it can't be merged left, obviously).
     * This also adds it to the recycler. */
    wmem_block_merge_free(allocator, extra);
}

/* BLOCK HELPERS */

/* Add a block to the allocator's embedded doubly-linked list of OS-level blocks
 * that it owns. */
static void
wmem_block_add_to_block_list(wmem_block_allocator_t *allocator,
                             wmem_block_hdr_t *block) {
    block->prev = NULL;
    block->next = allocator->block_list;
    if (block->next) {
        block->next->prev = block;
    }
    allocator->block_list = block;
    wmem_block_sorted_insert(allocator, block);
}

/* Remove a block from the allocator's embedded doubly-linked list of OS-level
 * blocks that it owns. */
static void
wmem_block_remove_from_block_list(wmem_block_allocator_t *allocator,
                                  wmem_block_hdr_t *block) {
    if (block->prev) {
        block->prev->next = block->next;
    } else {
        allocator->block_list = block->next;
    }

    if (block->next) {
        block->next->prev = block->prev;
    }
    wmem_block_sorted_remove(allocator, block);
}

/* Is the whole of this (normal) block one free chunk? */
static bool
wmem_block_is_empty(wmem_block_hdr_t *block) {
    wmem_block_chunk_t *chunk = WMEM_BLOCK_TO_CHUNK(block);

    return !chunk->used && !chunk->jumbo && chunk->last;
}

/* Initializes a single unused chunk at the beginning of the block, and
 * adds that chunk to the free list. */
static void
wmem_block_init_block(wmem_block_allocator_t *allocator,
                      wmem_block_hdr_t *block) {
    wmem_block_chunk_t *chunk;

    /* a new block contains one chunk, right at the beginning */
    chunk = WMEM_BLOCK_TO_CHUNK(block);

    chunk->used = false;
    chunk->jumbo = false;
    chunk->last = true;
    chunk->prev = 0;
    chunk->len = WMEM_BLOCK_SIZE - WMEM_BLOCK_HEADER_SIZE;

    /* now push that chunk onto the master list */
    wmem_block_push_master(allocator, chunk);
}

/* Creates a new block, and initializes it. */
static void
wmem_block_new_block(wmem_block_allocator_t *allocator) {
    wmem_block_hdr_t *block;

    /* allocate the new block and add it to the block list */
    block = (wmem_block_hdr_t *) wmem_alloc(NULL, WMEM_BLOCK_SIZE);

    /* wmem_alloc(NULL,...) calls AllocVecTags(MEMF_SHARED,...); if it returns
     * NULL (OOM) we must not proceed — writing through a NULL pointer would
     * silently corrupt low memory where address 0 may be mapped. */
    if (!block)
        return;

    wmem_block_os_add(allocator, block, WMEM_BLOCK_SIZE);
    wmem_block_add_to_block_list(allocator, block);

    /* initialize it */
    wmem_block_init_block(allocator, block);
}

/* JUMBO ALLOCATIONS */

/* Allocates special 'jumbo' blocks for sizes that won't fit normally. */
static void *
wmem_block_alloc_jumbo(wmem_block_allocator_t *allocator, const size_t size, const size_t alignment) {
    wmem_block_hdr_t *block;
    wmem_block_chunk_t *chunk;

    size_t total_len = size + alignment + sizeof(wmem_block_pre_t)
                           + WMEM_BLOCK_HEADER_SIZE
                           + WMEM_CHUNK_HEADER_SIZE;
    /* allocate a new block of exactly the right size */
    block = (wmem_block_hdr_t *) wmem_alloc(NULL, total_len);
    if(!block) return 0;
    wmem_block_os_add(allocator, block, total_len);

    /* add it to the block list */
    wmem_block_add_to_block_list(allocator, block);

    /* the new block contains a single jumbo chunk */
    chunk = WMEM_BLOCK_TO_CHUNK(block);
    chunk->last = true;
    chunk->used = true;
    chunk->jumbo = true;
    chunk->len = total_len - WMEM_BLOCK_HEADER_SIZE;
    chunk->prev = 0;
    void *data = (void*)align_address((uintptr_t)chunk + WMEM_CHUNK_HEADER_SIZE + sizeof(wmem_block_pre_t), alignment);

    wmem_block_pre_t *pre = WMEM_DATA_TO_PRE(data);
    pre->chunk = chunk;

    /* and return the data pointer */
    return data; //WMEM_CHUNK_TO_DATA(chunk);
}

/* Frees special 'jumbo' blocks of sizes that won't fit normally. */
static void
wmem_block_free_jumbo(wmem_block_allocator_t *allocator,
                      wmem_block_chunk_t *chunk) {
    wmem_block_hdr_t *block;

    block = WMEM_CHUNK_TO_BLOCK(chunk);

    wmem_block_remove_from_block_list(allocator, block);
    wmem_block_os_remove(allocator, block);

    wmem_free(NULL, block);
}

/* Reallocs special 'jumbo' blocks of sizes that won't fit normally. */
static void *
wmem_block_realloc_jumbo(wmem_block_allocator_t *allocator,
                         void *ptr,
                         const size_t size, const size_t alignment) {
    wmem_block_chunk_t *chunk = WMEM_DATA_TO_PRE(ptr)->chunk;
    size_t old_size = chunk->len - ((uintptr_t)ptr - (uintptr_t)chunk);

    if(old_size < size) {
        void *new_ptr = wmem_block_alloc_jumbo(allocator, size, alignment);
        memcpy(new_ptr, ptr, old_size);
        wmem_block_free_jumbo(allocator, chunk);

        return new_ptr; //WMEM_CHUNK_TO_DATA(WMEM_BLOCK_TO_CHUNK(block));
    }
    return ptr;
}

/* API */

static size_t
wmem_block_size(void *private_data, const void *ptr) {
    (void) private_data;
    wmem_block_chunk_t *chunk = WMEM_DATA_TO_PRE(ptr)->chunk;
    return chunk->len - ((uintptr_t)ptr - (uintptr_t)chunk);
}

/* A chunk for a request aligned beyond WMEM_ALIGN_AMOUNT is cut with room for
 * the worst padding, a whole alignment, though only part of it comes before
 * the data and the rest is left after it. JavaScriptCore asks for each of its
 * 16 KB blocks at 16 KB alignment, so each one cost 32 KB: seven to a 256 KB
 * block instead of fifteen.
 *
 * This gives the part before the data back as a free chunk of its own and
 * returns the chunk the data now lies in, its header just below the data;
 * the caller then gives back what is left after the data with
 * wmem_block_split_used_chunk(). A part before the data too small to be a
 * free chunk on the lists stays in the chunk. */
static wmem_block_chunk_t *
wmem_block_trim_aligned(wmem_block_allocator_t *allocator,
                        wmem_block_chunk_t *chunk, void *data) {
    wmem_block_chunk_t *used;
    size_t lead;

    /* Chunk lengths are multiples of WMEM_ALIGN_AMOUNT, counted from the chunk. */
    lead = ((uintptr_t) data - sizeof(wmem_block_pre_t) - WMEM_CHUNK_HEADER_SIZE - (uintptr_t) chunk) &
           ~(uintptr_t) (WMEM_ALIGN_AMOUNT - 1);
    if (lead < WMEM_ALIGN_SIZE(WMEM_CHUNK_HEADER_SIZE + sizeof(wmem_block_free_t)))
        return chunk;

    used = (wmem_block_chunk_t *) ((uint8_t *) chunk + lead);
    used->len = chunk->len - (uint32_t) lead;
    used->last = chunk->last;
    used->prev = (uint32_t) lead;
    used->used = true;
    used->jumbo = false;
    if (!used->last)
        WMEM_CHUNK_NEXT(used)->prev = used->len;

    /* 'chunk' keeps its own prev; it is on no list, since it was being handed out. */
    chunk->len = (uint32_t) lead;
    chunk->last = false;
    chunk->used = false;
    wmem_block_merge_free(allocator, chunk);

    return used;
}

static void *
wmem_block_alloc(void *private_data, const size_t size, int32_t alignment) {
    wmem_block_allocator_t *allocator = (wmem_block_allocator_t *) private_data;
    wmem_block_chunk_t *chunk;

#ifdef MEMORY_DEBUG
    D(("[block_alloc :] size == %ld, alignment = %ld\n", size, alignment));
#endif

    size_t needed = WMEM_CHUNK_HEADER_SIZE + alignment + sizeof(wmem_block_pre_t) + size;
    needed = WMEM_ALIGN_SIZE(needed);

    if (needed > WMEM_BLOCK_SIZE - WMEM_BLOCK_HEADER_SIZE) {
        return wmem_block_alloc_jumbo(allocator, size, alignment);
    }

    if (allocator->recycler_head && allocator->recycler_head->len >= needed) {
        /* If we can serve it from the recycler, do so. */
        chunk = allocator->recycler_head;
    } else {
        if (allocator->master_head && allocator->master_head->len < needed) {

            /* Recycle the head of the master list if necessary. */
            chunk = allocator->master_head;
            wmem_block_pop_master(allocator);
            wmem_block_add_to_recycler(allocator, chunk);
        }

        if (!allocator->master_head && allocator->spare != NULL &&
            wmem_block_is_empty(allocator->spare)) {
            /* free() kept an empty block. With no master chunk it is in the
             * recycler, but perhaps far behind the head, the only chunk looked
             * at above: use it before the OS is asked for another. */
            chunk = WMEM_BLOCK_TO_CHUNK(allocator->spare);
            wmem_block_remove_from_recycler(allocator, chunk);
            wmem_block_push_master(allocator, chunk);
        }

        if (!allocator->master_head) {        
            /* Allocate a new block if necessary. */
            wmem_block_new_block(allocator);
            /* wmem_block_new_block() may fail (OOM) and leave master_head
             * still NULL.  Return NULL here so malloc() can propagate ENOMEM
             * cleanly instead of crashing via wmem_block_split_free_chunk. */
            if (!allocator->master_head)
                return NULL;
        }

        chunk = allocator->master_head;
    }
    /* Split our chunk into two to preserve any trailing free space */
    wmem_block_split_free_chunk(allocator, chunk, size, alignment);

    /* Now cycle the recycler */
    wmem_block_cycle_recycler(allocator);

    /* mark it as used */
    chunk->used = true;
    void *data = (void*)align_address((uintptr_t)chunk + WMEM_CHUNK_HEADER_SIZE + sizeof(wmem_block_pre_t), alignment);

    if (alignment > (int32_t) WMEM_ALIGN_AMOUNT)
        chunk = wmem_block_trim_aligned(allocator, chunk, data);

    wmem_block_pre_t *pre = WMEM_DATA_TO_PRE(data);
    pre->chunk = chunk;

    if (alignment > (int32_t) WMEM_ALIGN_AMOUNT)
        wmem_block_split_used_chunk(allocator, data, size, alignment);

    /* and return the data pointer */
    return data; //WMEM_CHUNK_TO_DATA(chunk);
}

static void
wmem_block_free(void *private_data, void *ptr) {
    wmem_block_allocator_t *allocator = (wmem_block_allocator_t *) private_data;
    wmem_block_chunk_t *chunk;

    chunk = WMEM_DATA_TO_CHUNK(ptr);

    /* Ignore frees of pointers owned by a different allocator instance.
     * This prevents recycler/master list corruption on cross-thread free. */
    if (!wmem_block_owns_chunk(allocator, chunk)) {
        return;
    }
    
    if (chunk->jumbo) {
        wmem_block_free_jumbo(allocator, chunk);
        return;
    }

    /* mark it as unused */
    chunk->used = false;

    /* merge it with any other free chunks adjacent to it, so that contiguous
     * free space doesn't get fragmented */
    chunk = wmem_block_merge_free(allocator, chunk);

    /* Now cycle the recycler */
    wmem_block_cycle_recycler(allocator);

    /* If the merged chunk now covers the entire block (prev==0, last==true),
     * the block is completely unused.  Return it to the OS only if another
     * block is already empty, and keep it otherwise, so that at most one
     * empty block stays allocated and a tight alloc/free loop at the end of
     * a full block does not request and release OS memory on every turn.
     * Guard against cross-thread frees: a recycler chunk always has a
     * non-NULL free-header prev (circular-list invariant).  If prev is NULL
     * the chunk belongs to a different allocator's master list and must not
     * be touched here. */
    if (chunk->prev == 0 && chunk->last) {
        wmem_block_hdr_t *block = WMEM_CHUNK_TO_BLOCK(chunk);
        bool safe_to_release = false;

        if (allocator->spare == NULL || allocator->spare == block ||
            !wmem_block_is_empty(allocator->spare)) {
            allocator->spare = block;
            return;
        }

        /* There must be at least one OTHER block in the list. */
        if (block->prev != NULL || block->next != NULL) {
            if (chunk == allocator->master_head) {
                wmem_block_pop_master(allocator);
                safe_to_release = true;
            } else if (WMEM_CHUNK_DATA_LEN(chunk) >= sizeof(wmem_block_free_t) &&
                       WMEM_GET_FREE(chunk)->prev != NULL) {
                wmem_block_remove_from_recycler(allocator, chunk);
                safe_to_release = true;
            }

            if (safe_to_release) {
                wmem_block_remove_from_block_list(allocator, block);
                wmem_block_os_remove(allocator, block);
                wmem_free(NULL, block);
            }
        }
    }
}

static void *
wmem_block_realloc(void *private_data, void *ptr, const size_t size, int32_t alignment) {
    wmem_block_allocator_t *allocator = (wmem_block_allocator_t *) private_data;
    wmem_block_chunk_t *chunk;

    // chunk = wmem_block_get_chunk(allocator, ptr);
    chunk = WMEM_DATA_TO_CHUNK(ptr);

    /* Undefined input: pointer not owned by this allocator instance. */
    if (!wmem_block_owns_chunk(allocator, chunk)) {
        return NULL;
    }

    if (chunk->jumbo) {
        return wmem_block_realloc_jumbo(allocator, ptr, size, alignment);
    }

    uintptr_t new_ptr_supremum = WMEM_ALIGN_SIZE((uintptr_t)ptr + size);
    uintptr_t chunk_supremum = (uintptr_t)chunk + (chunk)->len;

    if (new_ptr_supremum > chunk_supremum) { // Let's assume that alignment is the same for old and new chunk
        /* grow */
        wmem_block_chunk_t *tmp;

        tmp = WMEM_CHUNK_NEXT(chunk);

        if (tmp && (!tmp->used) &&
            (new_ptr_supremum < chunk_supremum + tmp->len)) {
            /* the next chunk is free and has enough extra, so just grab
             * from that */
            size_t split_size;

            /* we ask for the next chunk to be split, but we don't end up
             * using the split chunk header (it just gets merged into this one),
             * so we want the split to be of (size - curdatalen - header_size).
             * However, this can underflow by header_size, so we do a quick
             * check here and floor the value to 0. */
            split_size = new_ptr_supremum - chunk_supremum;

            if (split_size < WMEM_CHUNK_HEADER_SIZE) {
                split_size = 0;
            } else {
                split_size -= WMEM_CHUNK_HEADER_SIZE;
            }

            wmem_block_split_free_chunk(allocator, tmp, split_size, 0);

            /* Now do a 'quickie' merge between the current block and the left-
             * hand side of the split. Simply calling wmem_block_merge_free
             * might confuse things, since we may temporarily have two blocks
             * to our right that are both free (and it isn't guaranteed to
             * handle that case). Update our 'next' count and last flag, and
             * our (new) successor's 'prev' count */
            chunk->len += tmp->len;
            chunk->last = tmp->last;
            tmp = WMEM_CHUNK_NEXT(chunk);
            if (tmp) {
                tmp->prev = chunk->len;
            }

            /* Now cycle the recycler */
            wmem_block_cycle_recycler(allocator);

            /* And return the same old pointer */
            return ptr;
        } else {
            /* no room to grow, need to alloc, copy, free */
            void *newptr;

            size_t old_size = chunk->len - ((uintptr_t)ptr - (uintptr_t)chunk);

            newptr = wmem_block_alloc(private_data, size, alignment);
            memcpy(newptr, ptr, old_size);
            wmem_block_free(private_data, ptr);

            /* No need to cycle the recycler, alloc and free both did that
             * already */

            return newptr;
        }
    } else if (new_ptr_supremum < chunk_supremum) {
        /* shrink */
        wmem_block_split_used_chunk(allocator, ptr, size, alignment);

        /* Now cycle the recycler */
        wmem_block_cycle_recycler(allocator);

        return ptr;
    }

    /* no-op */
    return ptr;
}

static void
wmem_block_free_all(void *private_data) {
    wmem_block_allocator_t *allocator = (wmem_block_allocator_t *) private_data;
    wmem_block_hdr_t *cur;
    wmem_block_chunk_t *chunk;

    /* the existing free lists are entirely irrelevant */
    allocator->master_head = NULL;
    allocator->recycler_head = NULL;

    /* iterate through the blocks, reinitializing each one */
    cur = allocator->block_list;

    while (cur) {
        chunk = WMEM_BLOCK_TO_CHUNK(cur);
        if (chunk->jumbo) {
            wmem_block_remove_from_block_list(allocator, cur);
            wmem_block_os_remove(allocator, cur);
            cur = cur->next;
            wmem_free(NULL, WMEM_CHUNK_TO_BLOCK(chunk));
        } else {
            wmem_block_init_block(allocator, cur);
            cur = cur->next;
        }
    }
}

static void
wmem_block_gc(void *private_data) {
    wmem_block_allocator_t *allocator = (wmem_block_allocator_t *) private_data;
    wmem_block_hdr_t *cur, *next;
    wmem_block_chunk_t *chunk;
    wmem_block_free_t *free_chunk;

    /* Walk through the blocks, adding used blocks to the new list and
     * completely destroying unused blocks. */
    cur = allocator->block_list;
    allocator->block_list = NULL;
    allocator->sorted_count = 0;        /* the kept blocks are added back */
    allocator->spare = NULL;            /* empty blocks are all released */
    ENTER();
    while (cur) {
        SHOWMSG("found block");
        chunk = WMEM_BLOCK_TO_CHUNK(cur);
        next = cur->next;

        if (!chunk->jumbo && !chunk->used && chunk->last) {
            SHOWMSG("free block");
            /* If the first chunk is also the last, and is unused, then
             * the block as a whole is entirely unused, so return it to
             * the OS and remove it from whatever lists it is in. */
            free_chunk = WMEM_GET_FREE(chunk);
            if (free_chunk->next) {
                WMEM_GET_FREE(free_chunk->next)->prev = free_chunk->prev;
            }
            if (free_chunk->prev) {
                WMEM_GET_FREE(free_chunk->prev)->next = free_chunk->next;
            }
            if (allocator->recycler_head == chunk) {
                if (free_chunk->next == chunk) {
                    allocator->recycler_head = NULL;
                } else {
                    allocator->recycler_head = free_chunk->next;
                }
            } else if (allocator->master_head == chunk) {
                allocator->master_head = free_chunk->next;
            }
            wmem_block_os_remove(allocator, cur);
            wmem_free(NULL, cur);
        } else {
            /* part of this block is used, so add it to the new block list */
            SHOWMSG("part of this block is used");
            wmem_block_add_to_block_list(allocator, cur);
        }

        cur = next;
    }
    LEAVE();
}

/* Walk every OS block and every chunk inside it, printing the full layout
 * on the serial port. Called through wmem_dump_allocator() with the memory
 * lock held. */
static void
wmem_block_dump(void *private_data) {
    wmem_block_allocator_t *allocator = (wmem_block_allocator_t *) private_data;
    wmem_block_hdr_t *block;
    uint32_t n_blocks = 0, n_used = 0, n_free = 0, n_jumbo = 0;
    uint64_t used_bytes = 0, free_bytes = 0, jumbo_bytes = 0;

    for (block = allocator->block_list; block != NULL; block = block->next) {
        wmem_block_chunk_t *chunk = WMEM_BLOCK_TO_CHUNK(block);

        n_blocks++;

        if (chunk->jumbo) {
            DebugPrintF("[clib4 dump] block %3lu @0x%08lx: JUMBO, chunk len %lu bytes (used)\n",
                        (unsigned long) n_blocks,
                        (unsigned long) (uintptr_t) block,
                        (unsigned long) chunk->len);
            n_jumbo++;
            jumbo_bytes += chunk->len;
            continue;
        }

        DebugPrintF("[clib4 dump] block %3lu @0x%08lx (%lu bytes):\n",
                    (unsigned long) n_blocks,
                    (unsigned long) (uintptr_t) block,
                    (unsigned long) WMEM_BLOCK_SIZE);

        do {
            DebugPrintF("[clib4 dump]   chunk @0x%08lx len %8lu (data %8lu) %s%s%s\n",
                        (unsigned long) (uintptr_t) chunk,
                        (unsigned long) chunk->len,
                        (unsigned long) WMEM_CHUNK_DATA_LEN(chunk),
                        chunk->used ? "USED" : "free",
                        (chunk == allocator->master_head) ? " [master head]" : "",
                        (chunk == allocator->recycler_head) ? " [recycler head]" : "");

            if (chunk->used) {
                n_used++;
                used_bytes += chunk->len;
            } else {
                n_free++;
                free_bytes += chunk->len;
            }

            chunk = WMEM_CHUNK_NEXT(chunk);
        } while (chunk != NULL);
    }

    DebugPrintF("[clib4 dump] block allocator summary: %lu OS blocks (%lu jumbo)\n",
                (unsigned long) n_blocks, (unsigned long) n_jumbo);
    DebugPrintF("[clib4 dump]   used chunks : %lu (%lu bytes incl. headers)\n",
                (unsigned long) n_used, (unsigned long) used_bytes);
    DebugPrintF("[clib4 dump]   free chunks : %lu (%lu bytes)\n",
                (unsigned long) n_free, (unsigned long) free_bytes);
    DebugPrintF("[clib4 dump]   jumbo bytes : %lu\n",
                (unsigned long) jumbo_bytes);
}

/* For mallinfo2(), with the memory lock held. */
static void
wmem_block_info(void *private_data, struct mallinfo2 *info) {
    wmem_block_allocator_t *allocator = (wmem_block_allocator_t *) private_data;
    wmem_block_hdr_t *block;

    for (block = allocator->block_list; block != NULL; block = block->next) {
        wmem_block_chunk_t *chunk = WMEM_BLOCK_TO_CHUNK(block);

        if (chunk->jumbo) {
            info->hblks++;
            info->hblkhd += WMEM_BLOCK_HEADER_SIZE + chunk->len;
            continue;
        }
        info->arena += WMEM_BLOCK_SIZE;
        for (; chunk != NULL; chunk = WMEM_CHUNK_NEXT(chunk)) {
            if (!chunk->used) {
                info->ordblks++;
                info->fordblks += chunk->len;
            }
        }
    }
    info->uordblks = info->arena - info->fordblks;
}

static void
wmem_block_allocator_cleanup(void *private_data) {
    /* wmem guarantees that free_all() is called directly before this, so
     * calling gc will return all our blocks to the OS automatically */
    wmem_block_gc(private_data);

    /* then just free the allocator structs */
    if (((wmem_block_allocator_t *) private_data)->sorted != NULL)
        wmem_free(NULL, ((wmem_block_allocator_t *) private_data)->sorted);
    wmem_free(NULL, private_data);
}

void
wmem_block_allocator_init(wmem_allocator_t *allocator) {
    wmem_block_allocator_t *block_allocator;

    block_allocator = wmem_new(NULL, wmem_block_allocator_t);

    allocator->walloc = &wmem_block_alloc;
    allocator->wrealloc = &wmem_block_realloc;
    allocator->wfree = &wmem_block_free;
    allocator->wsize = &wmem_block_size;

    allocator->free_all = &wmem_block_free_all;
    allocator->gc = &wmem_block_gc;
    allocator->cleanup = &wmem_block_allocator_cleanup;
    allocator->dump = &wmem_block_dump;
    allocator->info = &wmem_block_info;

    allocator->private_data = (void *) block_allocator;

    block_allocator->block_list = NULL;
    block_allocator->master_head = NULL;
    block_allocator->recycler_head = NULL;
#ifdef ARIAOS4
    block_allocator->os_count = 0;
    block_allocator->os_lost = false;
#endif
    block_allocator->sorted = NULL;
    block_allocator->sorted_count = 0;
    block_allocator->sorted_size = 0;
    block_allocator->sorted_lost = false;
    block_allocator->spare = NULL;
}

#ifdef ARIAOS4
int
wmem_block_os_blocks(const wmem_allocator_t *allocator, void **addr, size_t *size, int max) {
    const wmem_block_allocator_t *block_allocator;
    uint32_t i, count;

    if (allocator->type != WMEM_ALLOCATOR_BLOCK || allocator->private_data == NULL)
        return WMEM_OS_NOTABLE;
    block_allocator = (const wmem_block_allocator_t *) allocator->private_data;
    if (TypeOfMem((APTR) block_allocator) == 0 ||
        TypeOfMem((APTR) ((const char *) block_allocator + sizeof(*block_allocator) - 1)) == 0)
        return WMEM_OS_NOTABLE;
    count = block_allocator->os_count;
    if (block_allocator->os_lost || count > WMEM_OS_BLOCKS || count > (uint32_t) max)
        return WMEM_OS_LOST;
    for (i = 0; i < count; i++) {
        addr[i] = block_allocator->os_blocks[i].addr;
        size[i] = block_allocator->os_blocks[i].size;
    }
    return (int) count;
}

/*
 * Whether the chunks of a normal block add up: each header names its neighbours, none
 * runs past the block, the last ends it, and a free chunk long enough for its links has
 * them. Nothing is written and nothing asserted: a block that fails is only reported whole.
 */
static bool
wmem_block_walk_ok(const uint8_t *base, size_t size) {
    size_t offset = WMEM_BLOCK_HEADER_SIZE, chunks = 0;
    uint32_t prev = 0;

    while (offset + WMEM_CHUNK_HEADER_SIZE <= size && chunks++ < size / WMEM_CHUNK_HEADER_SIZE) {
        const wmem_block_chunk_t *chunk = (const wmem_block_chunk_t *) (base + offset);

        if (chunk->prev != prev || chunk->jumbo || chunk->len < WMEM_CHUNK_HEADER_SIZE ||
            (chunk->len & 3) != 0 || chunk->len > size - offset)
            return false;
        if (!chunk->used && !chunk->last && WMEM_CHUNK_DATA_LEN(chunk) >= sizeof(wmem_block_free_t) &&
            (WMEM_GET_FREE(chunk)->next == NULL || WMEM_GET_FREE(chunk)->prev == NULL))
            return false;
        offset += chunk->len;
        if (chunk->last)
            return offset == size;
        prev = chunk->len;
    }
    return false;
}

int
wmem_block_live_ranges(const wmem_allocator_t *allocator, wmem_live_fn say, void *data) {
    const wmem_block_allocator_t *block_allocator;
    uint32_t i, count;

    if (allocator->type != WMEM_ALLOCATOR_BLOCK || allocator->private_data == NULL)
        return WMEM_OS_NOTABLE;
    block_allocator = (const wmem_block_allocator_t *) allocator->private_data;
    if (TypeOfMem((APTR) block_allocator) == 0 ||
        TypeOfMem((APTR) ((const char *) block_allocator + sizeof(*block_allocator) - 1)) == 0)
        return WMEM_OS_NOTABLE;
    count = block_allocator->os_count;
    if (block_allocator->os_lost || count > WMEM_OS_BLOCKS)
        return WMEM_OS_LOST;
    for (i = 0; i < count; i++) {
        const uint8_t *base = (const uint8_t *) block_allocator->os_blocks[i].addr;
        size_t size = block_allocator->os_blocks[i].size, offset;
        size_t run = 0, runAt = 0;

        say(data, WMEM_LIVE_BLOCK, (void *) base, size);
        if (size != WMEM_BLOCK_SIZE || TypeOfMem((APTR) base) == 0 || TypeOfMem((APTR) (base + size - 1)) == 0 ||
            !wmem_block_walk_ok(base, size)) {
            /* A jumbo block is one chunk in use; anything else that does not add up may be in use anywhere. */
            say(data, WMEM_LIVE_WHOLE, (void *) base, size);
            continue;
        }
        /* Used chunks in a row are one range, headers included: a pointer to the data lies inside. */
        for (offset = WMEM_BLOCK_HEADER_SIZE; offset < size;) {
            const wmem_block_chunk_t *chunk = (const wmem_block_chunk_t *) (base + offset);

            if (chunk->used) {
                if (run == 0)
                    runAt = offset;
                run += chunk->len;
            } else if (run != 0) {
                say(data, WMEM_LIVE_RANGE, (void *) (base + runAt), run);
                run = 0;
            }
            offset += chunk->len;
        }
        if (run != 0)
            say(data, WMEM_LIVE_RANGE, (void *) (base + runAt), run);
    }
    return (int) count;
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
#endif /* ARIAOS4 */
