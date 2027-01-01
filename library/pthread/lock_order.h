/*
 * The lock order checker: which locks each thread holds, and the graph "B was
 * taken while A was held". A cycle in it is a possible deadlock, even if the
 * threads never met. See "Lock order checker" in README.md.
 *
 * This part is portable C: a lock and a thread are numbers, the caller gives the
 * memory and the output. It has no locking of its own: one call at a time, but
 * __lock_order_print(), which only reads a report that does not change any more.
 */
#ifndef _LOCK_ORDER_H
#define _LOCK_ORDER_H

#include <stddef.h>
#include <stdint.h>

#define LO_STACK 12 /* return addresses kept for a place */
#define LO_NAME  32
#define LO_GATES 16 /* locks kept that were held along with an order */
#define LO_CYCLE_MAX 16 /* locks in the longest cycle looked for */

/* Flags of a call */
#define LO_READ   1 /* a read lock */
#define LO_RWLOCK 2 /* the lock is a read-write lock */
#define LO_TRY    4 /* the call did not wait, or not for ever: no order to report */
#define LO_HANGS  8 /* a second lock by the owner waits for ever */
#define LO_MINE  16 /* the lock itself says that the caller holds it already, or still */
#define LO_FREES 32 /* unlock: it lets the lock go whoever holds it */

enum lo_kind {
    LO_CYCLE,
    LO_RELOCK,
    LO_UNLOCK,
    LO_DESTROY,
    LO_THREAD_END,
    /* From here on: something is full or was given up, said once each */
    LO_FULL_LOCKS,
    LO_FULL_HOLDS,
    LO_FULL_EDGES,
    LO_FULL_SEARCH,
    LO_FULL_REPORTS,
    LO_KINDS
};

/* Who does it, and where */
struct lo_place {
    unsigned thread;
    unsigned depth;
    char name[LO_NAME];
    void *stack[LO_STACK];
};

/* thread, in place.at, took "to" while it held "from", taken in "before" */
struct lo_step {
    uintptr_t from, to;
    uint32_t from_serial, to_serial;
    uint8_t from_flags, to_flags; /* LO_READ, LO_RWLOCK */
    uint8_t before_depth;
    struct lo_place at;
    void *before[LO_STACK];
};

/* A cycle: step[i].to is step[i + 1].from. The others: step[0].to is the lock and
 * step[0].at the place; step[0].before is where it was taken before (relock), and
 * step[1].at the thread that holds it, if steps is 2 (unlock, destroy). */
struct lo_report {
    enum lo_kind kind;
    unsigned steps;
    struct lo_step step[LO_CYCLE_MAX];
};

/* Sizes of the tables, each from 1 to 32767; search is the work spent on one new order */
struct lo_limits {
    unsigned locks, holds, edges, reports, search;
};

struct lock_order;

size_t __lock_order_size(const struct lo_limits *limits);
/* memory: __lock_order_size() zeroed bytes, aligned as malloc() does */
struct lock_order *__lock_order_init(void *memory, const struct lo_limits *limits);

/* thread is the thread's identity; at says how it is called, and where it is. */

/* Before a call that waits for the lock, or after one with LO_TRY got it */
void __lock_order_taken(struct lock_order *lo, uintptr_t thread, const struct lo_place *at, uintptr_t lock, unsigned flags);
void __lock_order_released(struct lock_order *lo, uintptr_t thread, const struct lo_place *at, uintptr_t lock, unsigned flags);
/* Reports a lock somebody holds; __lock_order_forget() is called when it is gone. */
void __lock_order_destroy(struct lock_order *lo, const struct lo_place *at, uintptr_t lock);
/* The lock is no more, or a new one at the same address */
void __lock_order_forget(struct lock_order *lo, uintptr_t lock);
/* quiet: locks still held are not reported */
void __lock_order_thread_end(struct lock_order *lo, uintptr_t thread, int quiet);

/* The next report nobody has got yet, or NULL. It stays as it is. */
const struct lo_report *__lock_order_next(struct lock_order *lo);

struct lo_output {
    void (*text)(void *context, const char *text);
    /* Describes a return address; the text is used up to size bytes. */
    void (*symbol)(void *context, void *address, char *buffer, size_t size);
    void *context;
};

void __lock_order_print(const struct lo_report *report, const struct lo_output *out);

#endif
