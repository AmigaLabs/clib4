/*
 * Tests library/stdlib/leak_table.c on the computer that builds clib4: `make -C tests/host`.
 * With -DFUZZ it is a libFuzzer target: a random graph of allocations, compared with a simple walk through it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../library/stdlib/leak_table.h"

#define check(what) do { if (!(what)) { printf("FAIL line %d: %s\n", __LINE__, #what); abort(); } } while (0)

static int given, fail_at;
static void *get(size_t size) {
    void *p;

    if (fail_at > 0 && --fail_at == 0)
        return NULL;
    p = malloc(size);
    memset(p, 0x55, size);
    given++;
    return p;
}
static void give_back(void *p) { check(p != NULL); given--; free(p); }

static void *const *who(uintptr_t a, uintptr_t last) {
    static void *c[LEAK_FRAMES];

    memset(c, 0, sizeof(c));
    c[0] = (void *) a;
    c[LEAK_FRAMES - 1] = (void *) last;
    return c;
}

static size_t count(struct leak_table *t, int reachable, size_t *bytes) {
    struct leak_group *g;
    size_t n, i, all = 0;

    *bytes = 0;
    g = leak_table_groups(t, reachable, &n);
    for (i = 0; i < n; i++) {
        all += g[i].count;
        *bytes += g[i].bytes;
    }
    if (g != NULL)
        give_back(g);
    return all;
}

static void groups(void) {
    struct leak_table t;
    struct leak_group *g;
    static char m[2500 * 16];
    size_t n, i, k, empty;

    check(leak_table_init(&t, get, give_back));
    g = leak_table_groups(&t, 0, &n);
    check(g == NULL && n == 0);
    /* Three callers; the second has the most bytes, the others differ in the last frame only */
    for (i = 0; i < 10; i++) leak_table_add(&t, m + 16 * i, 10, who(1, 1));
    for (i = 10; i < 15; i++) leak_table_add(&t, m + 16 * i, 1000, who(2, 1));
    for (i = 15; i < 16; i++) leak_table_add(&t, m + 16 * i, 101, who(1, 2));
    g = leak_table_groups(&t, 0, &n);
    check(n == 3 && g[0].count == 5 && g[0].bytes == 5000 && g[0].callers[0] == (void *) 2);
    check(g[1].count == 1 && g[1].bytes == 101 && g[1].callers[LEAK_FRAMES - 1] == (void *) 2);
    check(g[2].count == 10 && g[2].bytes == 100);
    give_back(g);
    check(leak_table_groups(&t, 1, &n) == NULL && n == 0);
    leak_table_remove(&t, m + 16 * 15);
    leak_table_remove(&t, m + 16 * 15);
    leak_table_remove(&t, m + 1);
    check(t.count == 15);
    /* No memory: it says that there is something */
    fail_at = 1;
    check(leak_table_groups(&t, 0, &n) == NULL && n == 15);
    fail_at = 2;
    check(leak_table_groups(&t, 0, &n) == NULL && n == 15);
    for (i = 0; i < 15; i++) leak_table_remove(&t, m + 16 * i);
    check(t.count == 0 && given == 1);
    fail_at = 1;
    leak_table_add(&t, m, 1, who(1, 1));
    check(t.count == 0 && t.missed == 1);
    /* Many, each with callers of its own, in no order of size */
    for (k = 0; k < 2; k++) {
        for (i = 0; i < 2500; i++) {
            if (k == 1 && t.count >= 2 * t.buckets) fail_at = 2; /* the larger table */
            leak_table_add(&t, m + 16 * i, (i * 7919) % 2503, who(i * 31 % 2503, 1));
        }
        check(t.count == 2500 && t.buckets == 2048 && t.missed == 1);
        for (i = 0, n = 0, empty = 0; i < t.buckets; i++) {
            empty += t.table[i] == NULL;
            struct leak_entry *e;
            size_t length = 0;
            for (e = t.table[i]; e != NULL; e = e->next) length++;
            if (length > n) n = length;
        }
        check(n < 20 && empty < t.buckets / 2);
        g = leak_table_groups(&t, 0, &n);
        check(n == 2500);
        for (i = 0; i < n; i++)
            check(g[i].count == 1 && (i == 0 || g[i - 1].bytes >= g[i].bytes));
        give_back(g);
        for (i = 0; i < 2500; i++) leak_table_remove(&t, m + 16 * i);
        check(t.count == 0);
    }
    leak_table_end(&t);
    check(given == 0 && t.table == NULL && t.buckets == 0);
    /* Cannot grow */
    check(leak_table_init(&t, get, give_back));
    for (i = 0; i < 2500; i++) {
        if (t.count >= 2 * t.buckets) fail_at = 2;
        leak_table_add(&t, m + 16 * i, 1, who(1, 1));
    }
    fail_at = 0;
    check(t.count == 2500 && t.buckets == 1024 && t.missed == 0);
    leak_table_end(&t);
    check(given == 0);
    fail_at = 1;
    check(!leak_table_init(&t, get, give_back));
}

static void marks(void) {
    struct leak_table t;
    void **a = calloc(4, sizeof(void *)), **b = calloc(4, sizeof(void *)), **c = calloc(4, sizeof(void *)), *d = malloc(3);
    void *root[3] = {NULL, NULL, NULL};
    struct leak_area area[2] = {{root, sizeof(root)}, {NULL, 0}};
    size_t bytes, size = 4 * sizeof(void *);

    check(leak_table_init(&t, get, give_back));
    check(leak_table_mark(&t, area, 1));
    leak_table_add(&t, a, size, who(1, 1));
    leak_table_add(&t, b, size, who(1, 1));
    leak_table_add(&t, c, size, who(1, 1));
    leak_table_add(&t, d, 3, who(1, 1));
    check(leak_table_mark(&t, area, 2) && count(&t, 0, &bytes) == 4 && bytes == 3 * size + 3);
    /* One past the end is not in it; the last byte is */
    root[0] = (char *) a + size;
    root[1] = (char *) d + 3;
    check(leak_table_mark(&t, area, 1) && count(&t, 1, &bytes) == (size_t) ((void *) root[0] == b || root[0] == c || root[0] == d));
    root[0] = root[1] = NULL;
    /* Through another, from the last word of the area, in a circle; an area that does not begin at a word */
    root[2] = (char *) a + size - 1;
    a[3] = b;
    b[0] = a;
    b[1] = (char *) d + 2;
    c[1] = c;
    root[0] = c; /* not in the area, which begins one byte later */
    area[1].start = (char *) root + 1;
    area[1].length = sizeof(root) - 2;
    check(leak_table_mark(&t, area + 1, 1) && count(&t, 1, &bytes) == 0);
    fail_at = 1;
    check(!leak_table_mark(&t, area + 1, 1));
    fail_at = 2;
    check(!leak_table_mark(&t, area + 1, 1) && count(&t, 1, &bytes) == 0);
    area[1].length++;
    check(leak_table_mark(&t, area + 1, 1) && count(&t, 1, &bytes) == 3 && bytes == 2 * size + 3);
    check(count(&t, 0, &bytes) == 1 && bytes == size);
    leak_table_end(&t);
    check(given == 0);
    free(a); free(b); free(c); free(d);
}

int LLVMFuzzerTestOneInput(const uint8_t *in, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *in, size_t n) {
    enum { N = 32, WORDS = 4 };
    static uintptr_t m[N * WORDS + 1], root[4];
    size_t size[N], i, k, there = 0, want = 0, want_bytes = 0, bytes;
    int live[N] = {0}, seen[N] = {0}, again = 1;
    struct leak_table t;
    struct leak_area areas[2] = {{root, 2 * sizeof(*root)}, {root + 2, 2 * sizeof(*root)}};

    memset(m, 0, sizeof(m));
    memset(root, 0, sizeof(root));
    check(leak_table_init(&t, get, give_back));
    for (i = 0; i + 2 < n; i += 3) {
        k = in[i] % N;
        if (in[i + 1] < 90 && !live[k]) {
            size[k] = in[i + 2] % (WORDS * sizeof(*m) + 1);
            leak_table_add(&t, m + k * WORDS, size[k], who(in[i + 2] % 5, 1));
            live[k] = 1;
        } else if (in[i + 1] < 120) {
            leak_table_remove(&t, m + k * WORDS);
            live[k] = 0;
        } else {
            uintptr_t v = (uintptr_t) m + (in[i + 2] * 256u + in[i + 1]) % sizeof(m);

            if (in[i + 1] & 1) m[k * WORDS + in[i + 1] / 2 % WORDS] = v;
            else root[k % 4] = v;
        }
    }
    check(leak_table_mark(&t, areas, 2));
    while (again) {
        again = 0;
        for (k = 0; k < N; k++) {
            uintptr_t from = (uintptr_t) (m + k * WORDS), to = from + (live[k] ? size[k] : 0);
            size_t j, w;

            if (seen[k] || !live[k]) continue;
            for (w = 0; w < 4; w++) seen[k] |= root[w] >= from && root[w] < to;
            for (j = 0; j < N; j++)
                for (w = 0; seen[j] && w < size[j] / sizeof(*m); w++)
                    seen[k] |= m[j * WORDS + w] >= from && m[j * WORDS + w] < to;
            again |= seen[k];
        }
    }
    for (k = 0; k < N; k++) {
        there += (size_t) live[k];
        want += (size_t) seen[k];
        want_bytes += seen[k] ? size[k] : 0;
    }
    check(t.count == there && count(&t, 1, &bytes) == want && bytes == want_bytes && count(&t, 0, &bytes) == there - want);
    leak_table_end(&t);
    check(given == 0);
    return 0;
}

#ifndef FUZZ
int main(void) {
    static uint8_t in[600];
    int i, k;

    groups();
    marks();
    for (k = 0; k < 3000; k++) {
        for (i = 0; i < (int) sizeof(in); i++) in[i] = (uint8_t) (rand() >> 7);
        LLVMFuzzerTestOneInput(in, (size_t) (k % 600));
    }
    puts("leak_table: OK");
    return 0;
}
#endif
