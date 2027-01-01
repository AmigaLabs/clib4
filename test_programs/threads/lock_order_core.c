/*
 * The core of the lock order checker (library/pthread/lock_order.c) by itself:
 * what it reports, what it does not, its text, and what happens when its tables
 * are full. No threads are needed, so this runs on any system:
 *   cc lock_order_core.c ../../library/pthread/lock_order.c && ./a.out
 * lock_order_model.c tries random sequences.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../library/pthread/lock_order.h"

static struct lock_order *lo;
static void *memory;
static char text[65536];
static int failed, where;

static void
check(int good, const char *what) {
    printf("%s: %s\n", good ? "ok" : "FAIL", what);
    if (!good) {
        failed++;
        printf("--- got\n%s---\n", text);
    }
}

static void
start(unsigned locks, unsigned holds, unsigned edges, unsigned reports, unsigned search) {
    const struct lo_limits max = { locks, holds, edges, reports, search };

    free(memory);
    memory = calloc(1, __lock_order_size(&max));
    lo = __lock_order_init(memory, &max);
}

static struct lo_place
place(unsigned thread) {
    struct lo_place at;

    memset(&at, 0, sizeof(at));
    at.thread = thread;
    at.depth = 2;
    snprintf(at.name, sizeof(at.name), "name%u", thread);
    at.stack[0] = (void *) (uintptr_t) ++where;
    at.stack[1] = (void *) (uintptr_t) 0xabc;
    return at;
}

static void
take(unsigned thread, uintptr_t lock, unsigned flags) {
    struct lo_place at = place(thread);

    __lock_order_taken(lo, thread, &at, lock, flags);
}

static void
give(unsigned thread, uintptr_t lock, unsigned flags) {
    struct lo_place at = place(thread);

    __lock_order_released(lo, thread, &at, lock, flags);
}

static void
destroy(unsigned thread, uintptr_t lock) {
    struct lo_place at = place(thread);

    __lock_order_destroy(lo, &at, lock);
}

static void
add_text(void *context, const char *line) {
    (void) context;
    strncat(text, line, sizeof(text) - strlen(text) - 1);
}

static void
symbol(void *context, void *address, char *buffer, size_t size) {
    (void) context;
    snprintf(buffer, size, "at%lu", (unsigned long) (uintptr_t) address);
}

/* The text of all the new reports; returns how many there are. */
static int
reports(void) {
    static const struct lo_output out = { add_text, symbol, NULL };
    const struct lo_report *r;
    int n = 0;

    text[0] = '\0';
    while ((r = __lock_order_next(lo)) != NULL) {
        __lock_order_print(r, &out);
        n++;
    }
    return n;
}

/* One thread takes the two locks and gives them back. */
static void
pair(unsigned thread, uintptr_t first, unsigned first_flags, uintptr_t second, unsigned second_flags) {
    take(thread, first, first_flags);
    take(thread, second, second_flags);
    give(thread, second, second_flags);
    give(thread, first, first_flags);
}

static void
orders(void) {
    int i;

    start(100, 100, 100, 50, 1000);
    where = 0;
    take(1, 0xa0, 0); /* 1 */
    take(1, 0xb0, 0); /* 2 */
    give(1, 0xb0, 0);
    give(1, 0xa0, 0);
    check(reports() == 0, "one order is no cycle");
    take(2, 0xb0, 0); /* 5 */
    take(2, 0xa0, 0); /* 6 */
    check(reports() == 1 && strcmp(text,
        "[clib4] lock check: possible deadlock, 2 locks are taken in different orders\n"
        "  thread 2 'name2' took mutex 0x000000a0 while it held mutex 0x000000b0:\n"
        "      #0 at6\n      #1 at2748\n"
        "    it had taken mutex 0x000000b0 here:\n"
        "      #0 at5\n      #1 at2748\n"
        "  thread 1 'name1' took mutex 0x000000b0 while it held mutex 0x000000a0:\n"
        "      #0 at2\n      #1 at2748\n"
        "    it had taken mutex 0x000000a0 here:\n"
        "      #0 at1\n      #1 at2748\n") == 0, "two orders, with the text");
    give(2, 0xa0, 0);
    give(2, 0xb0, 0);
    pair(1, 0xa0, 0, 0xb0, 0);
    pair(3, 0xb0, 0, 0xa0, 0);
    check(reports() == 0, "said once");
    __lock_order_forget(lo, 0xa0);
    pair(1, 0xa0, 0, 0xb0, 0);
    check(reports() == 0, "a new lock at the same address has no order yet");
    pair(1, 0xb0, 0, 0xa0, 0);
    check(reports() == 1, "and is reported for itself");

    start(100, 100, 100, 50, 1000);
    for (i = 0; i < 15; i++)
        pair(1, 0x100 + 16 * (uintptr_t) i, 0, 0x110 + 16 * (uintptr_t) i, 0);
    check(reports() == 0, "a chain is no cycle");
    pair(1, 0x1f0, 0, 0x100, 0);
    check(reports() == 1 && strstr(text, "16 locks are taken") != NULL, "a cycle of 16 locks");

    start(100, 100, 100, 50, 1000);
    for (i = 0; i < 16; i++)
        pair(1, 0x100 + 16 * (uintptr_t) i, 0, 0x110 + 16 * (uintptr_t) i, 0);
    pair(1, 0x200, 0, 0x100, 0);
    check(reports() == 1 && strstr(text, "too many or too long chains") != NULL, "one of 17 is not looked for, and that is said");

    start(100, 100, 100, 50, 1000);
    take(1, 0xa0, 0);
    take(1, 0xb0, 0);
    take(1, 0xc0, 0);
    give(1, 0xa0, 0); /* in any order */
    give(1, 0xb0, 0);
    give(1, 0xc0, 0);
    pair(2, 0xc0, 0, 0xa0, 0);
    check(reports() == 1 && strstr(text, " 2 locks"), "each lock held counts, not only the last one");

    start(100, 100, 100, 50, 1000);
    take(1, 0xa0, 0);
    give(1, 0xa0, 0);
    take(1, 0xb0, 0);
    give(1, 0xb0, 0);
    pair(1, 0xb0, 0, 0xa0, 0);
    check(reports() == 0, "a lock that was given back does not count");

    start(100, 100, 100, 50, 1000);
    pair(1, 0xa0, 0, 0xb0, 0);
    pair(2, 0xb0, 0, 0xa0, LO_TRY);
    check(reports() == 0, "a trylock has no order");
    take(2, 0xb0, LO_TRY);
    take(2, 0xa0, 0);
    check(reports() == 1, "but the lock it took has");
}

static void
gates(void) {
    unsigned i;

    start(100, 100, 400, 50, 1000);
    take(1, 0x10, 0);
    pair(1, 0xa0, 0, 0xb0, 0);
    give(1, 0x10, 0);
    take(2, 0x10, 0);
    pair(2, 0xb0, 0, 0xa0, 0);
    give(2, 0x10, 0);
    check(reports() == 0, "both orders under one lock");
    take(3, 0x10, 0);
    pair(3, 0xa0, 0, 0xb0, 0);
    give(3, 0x10, 0);
    check(reports() == 0, "and once more");
    pair(3, 0xa0, 0, 0xb0, 0);
    check(reports() == 1 && strstr(text, "thread 3 'name3' took mutex 0x000000b0") && strstr(text, "thread 2 'name2' took mutex 0x000000a0"),
          "until one comes without it, which is the one named");

    start(100, 100, 400, 50, 1000);
    take(1, 0x10, 0);
    pair(1, 0xa0, 0, 0xb0, 0);
    give(1, 0x10, 0);
    take(2, 0x20, 0);
    pair(2, 0xb0, 0, 0xa0, 0);
    check(reports() == 1, "each under another lock");

    start(100, 100, 400, 50, 1000);
    take(1, 0x10, LO_RWLOCK | LO_READ);
    pair(1, 0xa0, 0, 0xb0, 0);
    give(1, 0x10, LO_RWLOCK);
    take(2, 0x10, LO_RWLOCK);
    pair(2, 0xb0, 0, 0xa0, 0);
    give(2, 0x10, LO_RWLOCK);
    check(reports() == 0, "a reader and a writer of it are never together");
    take(2, 0x10, LO_RWLOCK | LO_READ);
    pair(2, 0xb0, 0, 0xa0, 0);
    check(reports() == 1, "two readers are");

    start(100, 100, 400, 50, 1000);
    for (i = 0; i < LO_GATES + 4; i++)
        take(1, 0x1000 + 16 * i, 0);
    take(1, 0xa0, 0);
    take(1, 0xb0, 0);
    __lock_order_thread_end(lo, 1, 1);
    take(2, 0x1000, 0);
    take(2, 0xb0, 0);
    take(2, 0xa0, 0);
    check(reports() == 0, "more locks held than are kept with an order");

    start(100, 100, 400, 50, 1000);
    take(3, 0x10, 0);
    take(3, 0x30, 0);
    pair(1, 0xa0, 0, 0xb0, 0);
    give(3, 0x10, 0);
    take(2, 0x10, 0);
    pair(2, 0xb0, 0, 0xa0, 0);
    check(reports() == 1, "a lock that another thread has is no help");

    start(100, 100, 400, 50, 1000);
    for (i = 0; i < 30; i++)
        pair(1, i == 0 ? 0xa0 : 0x1000 + 16 * i, 0, 0x1010 + 16 * i, 0);
    take(1, 0x10, 0);
    pair(1, 0xa0, 0, 0xb0, 0);
    pair(1, 0xb0, 0, 0xa0, 0);
    check(reports() == 0, "a long chain that does not lead back is no matter");
}

static void
read_locks(void) {
    const unsigned r = LO_RWLOCK | LO_READ, w = LO_RWLOCK;

    start(100, 100, 100, 50, 1000);
    pair(1, 0xa0, r, 0xb0, r);
    pair(2, 0xb0, r, 0xa0, r);
    check(reports() == 0, "only readers");
    pair(1, 0xa0, r, 0xb0, w);
    check(reports() == 0, "a writer that waits for readers, who wait for no writer");
    pair(1, 0xb0, r, 0xa0, w);
    check(reports() == 1 && strstr(text, "took rwlock 0x000000a0 (write) while it held rwlock 0x000000b0 (read)") &&
              strstr(text, "took rwlock 0x000000b0 (write) while it held rwlock 0x000000a0 (read)"), "two writers that wait for readers");

    start(100, 100, 100, 50, 1000);
    pair(1, 0xa0, w, 0xb0, r);
    pair(2, 0xb0, r, 0xa0, r);
    check(reports() == 0, "the new order begins with a read lock that is read");
    start(100, 100, 100, 50, 1000);
    pair(2, 0xb0, r, 0xa0, r);
    pair(1, 0xa0, w, 0xb0, r);
    check(reports() == 0, "the same, the other one first");
    start(100, 100, 100, 50, 1000);
    pair(1, 0xa0, r, 0xb0, 0);
    pair(2, 0xb0, 0, 0xa0, w);
    check(reports() == 1, "a mutex and a write lock");

    start(100, 100, 100, 50, 1000);
    take(1, 0xa0, r);
    take(1, 0xa0, r);
    give(1, 0xa0, w);
    give(1, 0xa0, w);
    check(reports() == 0, "a second read lock");
    take(1, 0xa0, w);
    take(1, 0xa0, r);
    give(1, 0xa0, w);
    give(1, 0xa0, w);
    check(reports() == 0, "a read lock by the writer nests in this library");
    where = 100;
    take(1, 0xa0, r);
    take(1, 0xa0, w);
    check(reports() == 1 && strcmp(text,
        "[clib4] lock check: thread 1 'name1' waits for itself: it holds rwlock 0x000000a0 already\n"
        "      #0 at102\n      #1 at2748\n"
        "    it had taken it here:\n"
        "      #0 at101\n      #1 at2748\n") == 0, "a write lock by a reader");
}

static void
single_locks(void) {
    start(100, 100, 100, 50, 1000);
    take(1, 0xa0, LO_HANGS);
    check(reports() == 0, "a mutex");
    take(1, 0xa0, LO_HANGS);
    check(reports() == 1 && strstr(text, "waits for itself: it holds mutex 0x000000a0 already") != NULL, "the same one again");
    take(1, 0xa0, LO_HANGS);
    check(reports() == 0, "said once");
    take(1, 0xb0, 0);
    take(1, 0xb0, 0);
    give(1, 0xb0, LO_MINE);
    give(1, 0xb0, LO_MINE);
    check(reports() == 0, "a recursive one");

    start(100, 100, 100, 50, 1000);
    where = 0;
    give(1, 0xa0, 0);
    check(reports() == 1 && strcmp(text,
        "[clib4] lock check: thread 1 'name1' unlocks mutex 0x000000a0, which it does not hold\n"
        "      #0 at1\n      #1 at2748\n") == 0, "unlock of a free one");
    give(1, 0xa0, 0);
    check(reports() == 0, "said once");
    give(1, 0xb0, LO_MINE);
    check(reports() == 0, "one that was taken before the checker knew of it");
    take(1, 0xb0, LO_MINE);
    take(1, 0xc0, 0);
    give(1, 0xc0, 0);
    pair(1, 0xc0, 0, 0xb0, 0);
    check(reports() == 0, "taken again, it is still not known");
    where = 10;
    take(2, 0xd0, 0);
    give(1, 0xd0, LO_FREES);
    check(reports() == 1 && strcmp(text,
        "[clib4] lock check: thread 1 'name1' unlocks mutex 0x000000d0, which it does not hold\n"
        "      #0 at12\n      #1 at2748\n"
        "    thread 2 'name2' holds it, taken here:\n"
        "      #0 at11\n      #1 at2748\n") == 0, "unlock of another thread's");
    __lock_order_thread_end(lo, 2, 0);
    check(reports() == 0, "which does not hold it any more then");
    take(2, 0xe0, 0);
    give(1, 0xe0, 0);
    (void) reports();
    __lock_order_thread_end(lo, 2, 0);
    check(reports() == 1, "but does if the unlock was refused");

    start(100, 100, 100, 50, 1000);
    where = 0;
    destroy(1, 0xa0);
    take(2, 0xa0, 0);
    take(1, 0xa0, 0); /* waits */
    destroy(3, 0xa0);
    check(reports() == 1 && strcmp(text,
        "[clib4] lock check: thread 3 'name3' destroys mutex 0x000000a0, which is locked\n"
        "      #0 at4\n      #1 at2748\n"
        "    thread 2 'name2' holds it, taken here:\n"
        "      #0 at2\n      #1 at2748\n") == 0, "destroy of a locked one");
    destroy(3, 0xa0);
    check(reports() == 0, "said once");
    __lock_order_forget(lo, 0xa0);
    give(2, 0xa0, 0);
    check(reports() == 1 && strstr(text, "unlocks mutex") != NULL, "nobody holds a new one");

    start(100, 100, 100, 50, 1000);
    where = 0;
    take(1, 0xa0, 0);
    take(1, 0xb0, 0);
    give(1, 0xb0, 0);
    __lock_order_thread_end(lo, 2, 0);
    check(reports() == 0, "the end of a thread without locks");
    __lock_order_thread_end(lo, 1, 0);
    check(reports() == 1 && strcmp(text,
        "[clib4] lock check: thread 1 'name1' has ended and still holds mutex 0x000000a0\n"
        "    it had taken it here:\n"
        "      #0 at1\n      #1 at2748\n") == 0, "the end of a thread with a lock");
    take(1, 0xb0, 0);
    take(1, 0xa0, 0);
    check(reports() == 1 && strstr(text, "possible deadlock") != NULL, "its orders stay, its locks do not");
    __lock_order_thread_end(lo, 1, 1);
    check(reports() == 0, "a quiet end");
}

static void
full_tables(void) {
    unsigned i;

    start(4, 100, 100, 50, 1000);
    for (i = 0; i < 1000; i++) {
        take(1, 0x1000 + 16 * i, 0);
        give(1, 0x1000 + 16 * i, 0);
    }
    check(reports() == 0, "a lock without an order needs no room");
    for (i = 0; i < 20; i++) {
        pair(1, 0x1000 + 16 * i, 0, 0x2000 + 16 * i, 0);
        __lock_order_forget(lo, (i & 1 ? 0x1000 : 0x2000) + 16 * i);
        take(1, 0x3000 + 16 * i, 0);
        __lock_order_thread_end(lo, 1, 1);
        take(1, 0x4000 + 16 * i, LO_MINE);
    }
    check(reports() == 0, "nor one whose orders or thread are gone, or that is not followed");
    for (i = 0; i < 6; i++)
        take(1, 0x1000 + 16 * i, 0);
    check(reports() == 1 && strcmp(text, "[clib4] lock check: too many locks, the further ones are not checked\n") == 0, "too many locks");
    for (i = 0; i < 6; i++)
        give(1, 0x1000 + 16 * i, 0);
    check(reports() == 0, "those that were not recorded are no errors");
    for (i = 0; i < 6; i++)
        __lock_order_forget(lo, 0x1000 + 16 * i);
    pair(1, 0xa0, 0, 0xb0, 0);
    pair(1, 0xb0, 0, 0xa0, 0);
    check(reports() == 1 && strstr(text, "possible deadlock") != NULL, "it goes on");

    start(100, 2, 100, 50, 1000);
    for (i = 0; i < 4; i++)
        take(1, 0x1000 + 16 * i, 0);
    for (i = 0; i < 4; i++)
        give(1, 0x1000 + 16 * i, 0);
    check(reports() == 1 && strcmp(text, "[clib4] lock check: too many locks held at once, the further ones are not checked\n") == 0,
          "too many locks held");
    start(4, 2, 100, 50, 1000);
    take(2, 0xa0, 0);
    take(2, 0xb0, 0);
    for (i = 0; i < 20; i++) {
        take(1, 0x1000 + 16 * i, 0);
        give(1, 0x1000 + 16 * i, 0);
    }
    check(reports() == 1 && strstr(text, "too many locks held") != NULL, "which need no room in the table of locks");

    start(100, 100, 2, 50, 1000);
    for (i = 0; i < 4; i++)
        pair(1, 0x1000 + 32 * i, 0, 0x1010 + 32 * i, 0);
    check(reports() == 1 && strcmp(text, "[clib4] lock check: too many lock orders, the further ones are not checked\n") == 0,
          "too many orders");
    pair(1, 0x1010, 0, 0x1000, 0);
    check(reports() == 0, "and not once more");

    start(100, 100, 100, 50, 3);
    pair(1, 0xa0, 0, 0x20, 0);
    pair(1, 0x20, 0, 0x30, 0);
    pair(1, 0x30, 0, 0x40, 0);
    pair(1, 0x40, 0, 0xa0, 0);
    check(reports() == 1 && strstr(text, "a lock order is part of too many or too long chains, not all of them were checked\n") != NULL,
          "too much to search");

    start(100, 100, 100, 2, 1000);
    give(1, 0xa0, 0);
    give(1, 0xb0, 0);
    give(1, 0xc0, 0);
    pair(1, 0x10, 0, 0x20, 0);
    pair(1, 0x20, 0, 0x10, 0);
    check(reports() == 3 && strstr(text, "mutex 0x000000b0, which it does not hold\n      #0") != NULL &&
              strstr(text, "000c0") == NULL && strcmp(strrchr(text, '[') , "[clib4] lock check: too many reports, this was the last one\n") == 0,
          "too many reports");
}

int
main(void) {
    orders();
    gates();
    read_locks();
    single_locks();
    full_tables();
    free(memory);
    printf("%d failed\n", failed);
    return failed != 0;
}
