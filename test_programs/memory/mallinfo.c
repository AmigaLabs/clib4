/*
 * mallinfo() and mallinfo2(): what they say has to follow what is allocated and
 * freed. Each allocator can be tried, with CLIB4_MEMORY_ALLOCATOR set to
 * 1 (simple), 2 (block, the usual one), 3 (strict) or 4 (block_fast).
 */
#include <malloc.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LARGE (20 * 1024 * 1024)

static int failed;

static void
check(int ok, const char *what) {
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        failed++;
}

static void
show(const char *when, const struct mallinfo2 *m) {
    printf("%-22s arena %9zu used %9zu free %9zu in %4zu pieces, large %9zu in %zu\n", when, m->arena, m->uordblks, m->fordblks, m->ordblks, m->hblkhd, m->hblks);
}

static size_t
used(const struct mallinfo2 *m) {
    return m->uordblks + m->hblkhd;
}

static void *
busy(void *arg) {
    int i;

    for (i = 0; i < 2000; i++)
        free(malloc((size_t) (i % 500 + 1)));
    return arg;
}

int
main(void) {
    static void *all[1000];
    struct mallinfo2 before, small, holes, large, after;
    struct mallinfo old;
    pthread_t thread;
    const char *kind = getenv("CLIB4_MEMORY_ALLOCATOR");
    const int fast = kind != NULL && atoi(kind) == 4; /* reuses nothing inside a block */
    int i, sound = 1;

    free(malloc(1));
    before = mallinfo2();
    show("before", &before);
    check(before.arena > 0, "there is memory");

    for (i = 0; i < 1000; i++)
        all[i] = malloc(1000);
    small = mallinfo2();
    show("1000 of 1000 bytes", &small);
    check(used(&small) - used(&before) >= 1000 * 1000, "all of it is counted");
    check(used(&small) - used(&before) < 1000 * 1200, "and not much more");

    for (i = 0; i < 1000; i += 2)
        free(all[i]);
    holes = mallinfo2();
    show("every other one freed", &holes);
    if (!fast)
        check(used(&small) - used(&holes) >= 500 * 1000, "what is freed is not in use");

    all[0] = malloc(LARGE);
    large = mallinfo2();
    show("a large one", &large);
    check(used(&large) - used(&holes) >= LARGE && used(&large) - used(&holes) < LARGE + 4096, "a large one is counted once");
    free(all[0]);

    for (i = 1; i < 1000; i += 2)
        free(all[i]);
    after = mallinfo2();
    show("all freed", &after);
    /* A block that is kept for later is free but for its header, which counts as used:
     * with small blocks (256 KB on ARiAOS4) more than one can be there. */
    if (!fast)
        check(used(&after) < used(&before) + 512, "nothing is left");

    old = mallinfo();
    after = mallinfo2();
    check((size_t) old.arena == after.arena && (size_t) old.uordblks == after.uordblks && (size_t) old.fordblks == after.fordblks &&
          (size_t) old.ordblks == after.ordblks && (size_t) old.hblks == after.hblks && (size_t) old.hblkhd == after.hblkhd, "mallinfo() says the same");

    if (pthread_create(&thread, NULL, busy, NULL) == 0) {
        for (i = 0; i < 200; i++) {
            after = mallinfo2();
            sound = sound && after.arena == after.uordblks + after.fordblks;
        }
        pthread_join(thread, NULL);
    }
    check(sound, "used and free make up the arena, also while a thread allocates");

    printf(failed ? "FAILED\n" : "OK\n");
    return failed ? 5 : 0;
}
