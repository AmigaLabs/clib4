/*
 * Tests library/wmem/guard_heap.c on the computer that builds clib4: `make -C tests/host`.
 * With -DFUZZ it is a libFuzzer target: the input is a list of calls, compared with a simple model.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../library/wmem/guard_heap.h"

#define check(what) do { if (!(what)) { printf("FAIL line %d: %s\n", __LINE__, #what); abort(); } } while (0)

/* The system: pages out of malloc(), and what of them is closed */
#define PIECES 4096
static struct piece { char *pages, *memory; size_t length; unsigned char *closed; } piece[PIECES];
static int pieces, nodes, no_pages, no_nodes;

static void *get(size_t length, size_t alignment) {
    char *memory;
    struct piece *p;
    int i;

    if (no_pages > 0 || length > (64u << 20))
        return NULL;
    for (i = 0; i < PIECES && piece[i].pages != NULL; i++)
        ;
    check(i < PIECES);
    check(alignment >= GUARD_PAGE && (alignment & (alignment - 1)) == 0 && length % GUARD_PAGE == 0);
    memory = malloc(length + alignment);
    check(memory != NULL);
    p = &piece[i];
    p->memory = memory;
    p->pages = (char *) (((uintptr_t) memory + alignment - 1) & ~(uintptr_t) (alignment - 1));
    p->length = length;
    p->closed = calloc(1, length / GUARD_PAGE);
    memset(p->pages, 0, length);
    pieces++;
    return p->pages;
}

static struct piece *piece_of(const void *address) {
    int i;

    for (i = 0; i < PIECES; i++)
        if (piece[i].pages != NULL && (uintptr_t) address - (uintptr_t) piece[i].pages < piece[i].length)
            return &piece[i];
    return NULL;
}

static void change(void *pages, size_t length, unsigned char closed) {
    struct piece *p = piece_of(pages);
    size_t i, first;

    check(p != NULL && length > 0 && length % GUARD_PAGE == 0);
    first = (size_t) ((char *) pages - p->pages);
    check(first % GUARD_PAGE == 0 && first + length <= p->length);
    for (i = first / GUARD_PAGE; i < (first + length) / GUARD_PAGE; i++)
        p->closed[i] = closed;
}

static void close_(void *pages, size_t length) { change(pages, length, 1); }
static void open_(void *pages, size_t length) { change(pages, length, 0); }

static void give_back(void *pages, size_t length) {
    struct piece *p = piece_of(pages);
    size_t i;

    check(p != NULL && p->pages == pages && p->length == length);
    for (i = 0; i < length / GUARD_PAGE; i++)
        check(!p->closed[i]); /* the system writes to memory it gets back */
    free(p->memory);
    free(p->closed);
    memset(p, 0, sizeof(*p));
    pieces--;
}

static void *node_get(size_t size) {
    void *node;

    if (no_nodes > 0 && --no_nodes == 0)
        return NULL;
    check(size == sizeof(struct guard_block) || (size & (size - 1)) == 0);
    node = malloc(size);
    memset(node, 0x55, size);
    nodes++;
    return node;
}

static void node_free(void *node) {
    check(node != NULL);
    nodes--;
    free(node);
}

static uintptr_t call_number;
static void callers(void **frames, int count) {
    check(count == GUARD_FRAMES);
    frames[0] = (void *) ++call_number;
}

static const struct guard_system fake = {get, give_back, close_, open_, node_get, node_free, callers};

static int closed(const char *p) {
    struct piece *q = piece_of(p);

    return q == NULL || q->closed[(size_t) (p - q->pages) / GUARD_PAGE];
}

/* All that must hold for a new allocation */
static void look(const struct guard_heap *h, char *p, size_t size, size_t alignment, int before) {
    size_t i;

    check(((uintptr_t) p & (alignment - 1)) == 0);
    for (i = 0; i < size; i++)
        check((unsigned char) p[i] == GUARD_NEW && (i % 512 != 0 || !closed(p + i)));
    if (size > 0)
        check(!closed(p + size - 1));
    if (before) {
        check(((uintptr_t) p & (GUARD_PAGE - 1)) == 0);
        check(closed(p - 1));
    } else {
        for (i = 0; !closed(p + size + i); i++)
            check((unsigned char) p[size + i] == GUARD_MARGIN);
        check(i < alignment || size == 0);
    }
    check(guard_heap_find(h, p) != NULL && guard_heap_find(h, p)->size == size && guard_heap_find(h, p)->data == p);
}

static void each_mode(int before) {
    static const size_t sizes[] = {0, 1, 4, 15, 16, 17, 100, 4079, 4080, 4081, 4095, 4096, 4097, 8192, 100000};
    static const size_t alignments[] = {1, 4, 8, 16, 32, 1024, 4096, 8192, 65536};
    struct guard_heap h;
    const struct guard_block *b;
    const char *at;
    size_t i, k;
    char *p, *q;

    check(guard_heap_init(&h, &fake, before, 1 << 20));
    for (i = 0; i < sizeof(sizes) / sizeof(*sizes); i++) {
        for (k = 0; k < sizeof(alignments) / sizeof(*alignments); k++) {
            p = guard_heap_alloc(&h, sizes[i], alignments[k]);
            check(p != NULL);
            look(&h, p, sizes[i], alignments[k], before);
            memset(p, 0, sizes[i]);
            check(h.in_use_count == 1 && h.in_use == piece_of(p)->length);
            check(guard_heap_free(&h, p, &b, &at) == GUARD_OK && at == NULL && b->size == sizes[i]);
            check(b->freed && b->allocated_by[0] != NULL && b->allocated_by[0] < b->freed_by[0] && b->allocated_by[GUARD_FRAMES - 1] == NULL);
            check(h.in_use == 0 && h.in_use_count == 0);
            check(closed(p) && closed(p + (sizes[i] ? sizes[i] - 1 : 0)) && guard_heap_find(&h, p) == NULL);
        }
    }
    /* Freed twice; not an allocation; inside of one */
    p = guard_heap_alloc(&h, 100, 16);
    q = guard_heap_alloc(&h, 100, 16);
    check(guard_heap_free(&h, p, &b, &at) == GUARD_OK);
    check(guard_heap_free(&h, p, &b, &at) == GUARD_TWICE && b->data == p && at == NULL);
    check(guard_heap_free(&h, q + 16, &b, &at) == GUARD_UNKNOWN && b != NULL && b->data == q);
    check(guard_heap_free(&h, &h, &b, &at) == GUARD_UNKNOWN && b == NULL);
    check(guard_heap_at(&h, piece_of(q)->pages) == guard_heap_find(&h, q));
    check(guard_heap_at(&h, piece_of(q)->pages + piece_of(q)->length - 1) == guard_heap_find(&h, q));
    check(guard_heap_at(&h, piece_of(q)->pages + piece_of(q)->length) != guard_heap_find(&h, q));
    check(guard_heap_at(&h, piece_of(q)->pages - 1) != guard_heap_find(&h, q));
    check(guard_heap_free(&h, q, &b, &at) == GUARD_OK);
    /* Each byte of the margins is seen, also the first and the last */
    {
        size_t step = before ? 0 : GUARD_PAGE - 112, n;

        for (n = 0; n < GUARD_PAGE; n++) {
            if (n >= step && n < step + 100)
                continue;
            p = guard_heap_alloc(&h, 100, 16);
            check(p == piece_of(p)->pages + (before ? GUARD_PAGE : 0) + step);
            p[(long) n - (long) step]++;
            check(guard_heap_free(&h, p, &b, &at) == GUARD_WRITTEN && at == p + ((long) n - (long) step) && b->freed);
        }
    }
    guard_heap_end(&h);
    check(pieces == 0 && nodes == 0);
}

static void kept_for_a_while(void) {
    struct guard_heap h;
    const struct guard_block *b;
    const char *at;
    char *p[10], *big;
    int i;

    check(guard_heap_init(&h, &fake, 0, 5 * 2 * GUARD_PAGE));
    for (i = 0; i < 10; i++)
        p[i] = guard_heap_alloc(&h, 10, 16);
    for (i = 0; i < 10; i++) {
        check(guard_heap_free(&h, p[i], &b, &at) == GUARD_OK);
        check(pieces == 10 - (i > 4 ? i - 4 : 0));
    }
    /* The last five are, in this order */
    for (i = 0; i < 10; i++)
        check((guard_heap_at(&h, p[i]) != NULL) == (i >= 5));
    check(h.kept == 5 * 2 * GUARD_PAGE && h.blocks == 5);
    /* One that is larger than all that is kept: only it stays */
    big = guard_heap_alloc(&h, 20 * GUARD_PAGE, 16);
    check(guard_heap_free(&h, big, &b, &at) == GUARD_OK && b->data == big && pieces == 1);
    check(guard_heap_free(&h, big, &b, &at) == GUARD_TWICE);
    p[0] = guard_heap_alloc(&h, 1, 1);
    check(guard_heap_free(&h, p[0], &b, &at) == GUARD_OK && pieces == 1 && h.kept == 2 * GUARD_PAGE);
    guard_heap_end(&h);
    check(pieces == 0 && nodes == 0);
}

static int fail_first;
static void *get_later(size_t length, size_t alignment) {
    return fail_first > 0 && fail_first-- ? NULL : get(length, alignment);
}

static void without_memory(void) {
    struct guard_system s = fake;
    struct guard_heap h;
    const struct guard_block *b;
    const char *at;
    char *p, *q;
    int i;

    no_nodes = 1;
    check(!guard_heap_init(&h, &fake, 0, 0));
    s.get = get_later;
    check(guard_heap_init(&h, &s, 0, 1 << 20));
    for (i = 0; i < 3; i++) {
        p = guard_heap_alloc(&h, 1, 1);
        check(guard_heap_free(&h, p, &b, &at) == GUARD_OK);
    }
    /* What is kept goes, as much as needed */
    fail_first = 2;
    q = guard_heap_alloc(&h, 1, 1);
    check(q != NULL && pieces == 2 && h.kept == 2 * GUARD_PAGE);
    fail_first = 100;
    i = nodes;
    check(guard_heap_alloc(&h, 1, 1) == NULL && pieces == 1 && nodes == i - 1);
    fail_first = 0;
    no_nodes = 1;
    check(guard_heap_alloc(&h, 1, 1) == NULL && pieces == 1);
    /* Sizes near the end of the address space */
    check(guard_heap_alloc(&h, SIZE_MAX, 16) == NULL);
    check(guard_heap_alloc(&h, SIZE_MAX - GUARD_PAGE, 16) == NULL);
    check(guard_heap_alloc(&h, SIZE_MAX - 2 * GUARD_PAGE, 16) == NULL);
    check(guard_heap_alloc(&h, SIZE_MAX - 3 * 65536, 65536) == NULL);
    check(h.in_use_count == 1);
    /* None is kept now; the next one is the first again */
    check(h.oldest == NULL && h.newest == NULL);
    check(guard_heap_free(&h, q, &b, &at) == GUARD_OK && h.oldest == b && h.newest == b);
    guard_heap_end(&h);
    check(pieces == 0 && nodes == 0 && h.table == NULL && h.blocks == 0);
}

/* The table grows, and goes on when it cannot */
static void many(int cannot) {
    static char *p[3000];
    struct guard_heap h;
    const struct guard_block *b;
    const char *at;
    size_t longest = 0, n;
    int i, k;

    check(guard_heap_init(&h, &fake, 0, 0));
    {
        for (i = 0; i < 3000; i++) {
            if (cannot && h.blocks >= 2 * h.buckets)
                no_nodes = 2; /* not the block but the table */
            p[i] = guard_heap_alloc(&h, 8, 8);
            check(p[i] != NULL);
        }
        check(h.buckets == (cannot ? 1024 : 2048) && h.blocks == 3000);
        for (i = 0; i < (int) h.buckets; i++) {
            n = 0;
            for (b = h.table[i]; b != NULL; b = b->next)
                n++;
            if (n > longest)
                longest = n;
        }
        /* They are spread: nearly as well as by chance, which leaves e^-(blocks / buckets) of the buckets empty */
        for (i = 0, k = 0; i < (int) h.buckets; i++)
            k += h.table[i] == NULL;
        check(longest < 20 && k < (int) h.buckets * 2 / 5);
        for (i = 0; i < 3000; i++)
            check(guard_heap_at(&h, p[i]) == guard_heap_find(&h, p[i]));
        check(guard_heap_written(&h, &at) == NULL);
        /* The first bucket is one like the others */
        if (h.table[0] != NULL) {
            h.table[0]->data[-1]++;
            check(guard_heap_written(&h, &at) == h.table[0]);
            h.table[0]->data[-1]--;
        }
        for (i = 0; i < 3000; i += 7) {
            p[i][-1]++;
            check(guard_heap_written(&h, &at) == guard_heap_find(&h, p[i]) && at == p[i] - 1);
            p[i][-1]--;
        }
        p[1][-1]++; /* freed ones cannot be read */
        check(guard_heap_free(&h, p[1], &b, &at) == GUARD_WRITTEN && guard_heap_written(&h, &at) == NULL);
        for (i = 0; i < 3000; i++)
            check(guard_heap_free(&h, p[i], &b, &at) == (i == 1 ? GUARD_TWICE : GUARD_OK) || i == 1);
    }
    no_nodes = 0;
    guard_heap_end(&h);
    check(pieces == 0 && nodes == 0);
}

int LLVMFuzzerTestOneInput(const uint8_t *in, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *in, size_t n) {
    struct { char *p; size_t size; int freed, written; } m[64];
    struct guard_heap h;
    const struct guard_block *b;
    const char *at;
    size_t i, used = 0, live = 0;
    int before;

    if (n < 2)
        return 0;
    before = in[0] & 1;
    check(guard_heap_init(&h, &fake, before, (size_t) in[1] * 4096));
    for (i = 2; i + 3 < n; i += 4) {
        size_t size = in[i + 1] | (size_t) (in[i + 2] & 0x3f) << 8, k = in[i + 3] % 64;
        size_t alignment = (size_t) 1 << (in[i + 3] % 15);

        if (in[i] % 4 < 2 && used < 64) {
            m[used].p = guard_heap_alloc(&h, size, alignment);
            m[used].size = size;
            m[used].freed = m[used].written = 0;
            look(&h, m[used].p, size, alignment, before);
            used++;
            live++;
        } else if (k < used) {
            if (in[i] % 4 == 2 && !m[k].freed) {
                /* Any byte of the piece that is open */
                struct piece *q = piece_of(m[k].p);
                char *p = q->pages + size % q->length;

                if (!closed(p) && (p < m[k].p || p >= m[k].p + m[k].size)) {
                    *p = (char) in[i];
                    if (in[i] != GUARD_MARGIN)
                        m[k].written = 1;
                }
            } else if (in[i] % 4 == 3) {
                enum guard_error e = guard_heap_free(&h, m[k].p, &b, &at);

                if (!m[k].freed) {
                    check(e == (m[k].written ? GUARD_WRITTEN : GUARD_OK) && b->data == m[k].p && b->size == m[k].size);
                    check((at != NULL) == m[k].written && h.in_use_count == --live);
                    m[k].freed = 1;
                } else if (e != GUARD_TWICE) {
                    /* Its pages are gone, and may be another's now */
                    size_t j, others = 0;

                    for (j = 0; j < used; j++)
                        others += j != k && !m[j].freed && m[j].p == m[k].p;
                    check(e == GUARD_UNKNOWN || others == 1);
                    if (e != GUARD_UNKNOWN)
                        break;
                }
            }
        }
        check(h.kept <= h.keep || h.oldest == h.newest);
    }
    guard_heap_end(&h);
    check(pieces == 0 && nodes == 0);
    return 0;
}

#ifndef FUZZ
int main(void) {
    static uint8_t in[4000];
    int i, k;

    each_mode(0);
    each_mode(1);
    kept_for_a_while();
    without_memory();
    for (k = 0; k < 4; k++) /* other addresses each time */
        many(k & 1);
    for (k = 0; k < 200; k++) {
        for (i = 0; i < (int) sizeof(in); i++)
            in[i] = (uint8_t) (rand() >> 7);
        LLVMFuzzerTestOneInput(in, 400);
    }
    puts("guard_heap: OK");
    return 0;
}
#endif
