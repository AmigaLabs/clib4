/*
 * Tests library/debug/sample_table.c on the computer that builds clib4: `make -C tests/host`.
 * With -DFUZZ it is a libFuzzer target: random stacks, compared with a plain list.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../library/debug/sample_table.h"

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

/* Addresses 16 * f + n are in function f; function 0 has no name */
#define AT(f, n) ((const void *) (uintptr_t) (16 * (f) + (n)))
static const char *const functions[8] = {NULL, "one", "two", "three", "a b", "x;\nz", "", "seven"};
static const char *name(void *context, const void *address) {
    (void) context;
    return functions[(uintptr_t) address / 16 % 8];
}

static char out[1 << 20];
static size_t used;
static void write_(void *context, const char *text, size_t length) {
    check(context == out && length > 0 && used + length < sizeof(out));
    memcpy(out + used, text, length);
    used += length;
    out[used] = 0;
}

static int line(const char *text) {
    char *p = strstr(out, text);

    return p != NULL && (p == out || p[-1] == '\n') && strchr(text, '\n') != NULL;
}

static int lines(void) {
    int n = 0;
    const char *p;

    for (p = out; *p; p++)
        n += *p == '\n';
    return n;
}

static void simple(void) {
    struct sample_table t;
    const void *f[SAMPLE_DEPTH + 9];
    static const char other[] = "main";
    const char *main_ = "main";
    int i, k;

    check(sample_table_init(&t, get, give_back));
    f[0] = AT(1, 1); f[1] = AT(2, 1); f[2] = AT(3, 1);
    sample_table_add(&t, main_, f, 3, 5);
    sample_table_add(&t, main_, f, 3, 6);
    check(t.count == 1 && t.total == 11);
    f[0] = AT(1, 2); /* another place in the same function */
    sample_table_add(&t, main_, f, 3, 100);
    check(t.count == 2);
    sample_table_add(&t, main_, f, 2, 7);           /* less deep */
    sample_table_add(&t, main_, f, 0, 1);           /* nothing but the thread */
    sample_table_add(&t, "a thread", f, 3, UINT64_MAX - 1000);
    f[1] = AT(0, 3);
    f[2] = AT(4, 3);
    f[3] = AT(5, 3);
    f[4] = AT(6, 3);
    sample_table_add(&t, main_, f, 5, 10);
    check(t.count == 6);
    check(sample_table_write(&t, 0, name, write_, out));
    check(line("main;three;two;one 111\n") && line("main;two;one 7\n") && line("main 1\n"));
    check(line("a_thread;three;two;one 18446744073709550615\n") && line("main;;x:_z;a_b;one 10\n") && lines() == 5);
    sample_table_end(&t);
    check(given == 0 && t.table == NULL && t.count == 0);

    /* The second frame is the link register */
    used = 0;
    check(sample_table_init(&t, get, give_back));
    f[0] = AT(1, 1); f[1] = AT(2, 1); f[2] = AT(3, 1); sample_table_add(&t, main_, f, 3, 1); /* the caller */
    f[0] = AT(2, 1); f[1] = AT(2, 5); f[2] = AT(3, 1); sample_table_add(&t, main_, f, 3, 2); /* in itself */
    f[0] = AT(7, 1); f[1] = AT(3, 1); f[2] = AT(3, 1); sample_table_add(&t, main_, f, 3, 4); /* twice */
    f[0] = AT(3, 1); f[1] = AT(1, 1); sample_table_add(&t, main_, f, 2, 8);                  /* no more than that */
    f[0] = AT(4, 1); f[1] = AT(4, 1); sample_table_add(&t, main_, f, 2, 16);
    f[0] = AT(1, 1); sample_table_add(&t, main_, f, 1, 32);
    f[0] = AT(1, 1); f[1] = AT(2, 1); f[2] = AT(3, 1); f[3] = AT(3, 2); sample_table_add(&t, main_, f, 4, 64);
    check(sample_table_write(&t, 1, name, write_, out));
    check(line("main;three;two;one 1\n") && line("main;three;two 2\n") && line("main;three;seven 4\n") && line("main;one;three 8\n"));
    check(line("main;a_b 16\n") && line("main;one 32\n") && line("main;three;three;two;one 64\n") && lines() == 7);
    /* No memory for the names; for one stack of them; then the whole again */
    fail_at = 1;
    check(!sample_table_write(&t, 1, name, write_, out));
    fail_at = 3;
    check(!sample_table_write(&t, 1, name, write_, out));
    sample_table_end(&t);
    check(given == 0);

    /* The pointer of the thread's name counts; too deep; no memory; many */
    used = 0;
    check(sample_table_init(&t, get, give_back));
    for (i = 0; i < SAMPLE_DEPTH + 9; i++) f[i] = AT(1, 1);
    f[SAMPLE_DEPTH - 1] = AT(2, 1);
    f[SAMPLE_DEPTH] = AT(3, 1);
    sample_table_add(&t, main_, f, SAMPLE_DEPTH + 9, 1);
    sample_table_add(&t, main_, f, SAMPLE_DEPTH, 1);
    check(t.count == 1);
    check(sample_table_write(&t, 0, name, write_, out) && !strncmp(out, "main;two;one;", 13) && used == 4 + 4 * SAMPLE_DEPTH + 3);
    sample_table_add(&t, other == main_ ? "main " : other, f, 1, 1);
    check(t.count == 2);
    fail_at = 1;
    sample_table_add(&t, main_, f, 2, 50);
    check(t.count == 2 && t.missed == 50 && t.total == 53);
    for (k = 0; k < 2; k++) {
        size_t longest = 0, empty = 0;

        for (i = 0; i < 600; i++) {
            f[0] = AT(i + 20, 4 * k);
            if (k == 1 && t.count >= 2 * t.buckets)
                fail_at = 2; /* the larger table */
            sample_table_add(&t, main_, f, 1, 1);
            fail_at = 0;
            sample_table_add(&t, main_, f, 1, 1);
        }
        check(t.count == 2 + 600u * (k + 1) && t.buckets == 512 && t.missed == 50);
        for (i = 0; i < 512; i++) {
            struct sample *s;
            size_t n = 0;

            for (s = t.table[i]; s != NULL; s = s->next) n++;
            if (n > longest) longest = n;
            empty += n == 0;
        }
        check(longest < 16 && empty < 256);
    }
    sample_table_end(&t);
    check(given == 0);
    fail_at = 1;
    check(!sample_table_init(&t, get, give_back));
}

int LLVMFuzzerTestOneInput(const uint8_t *in, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *in, size_t n) {
    static const char *const threads[2] = {"main", "two;"};
    static struct { const void *f[8]; int depth, thread; uint64_t weight; } list[512];
    struct sample_table t;
    size_t i = 0, k, count = 0;
    uint64_t total = 0, written = 0;
    char *p;

    check(sample_table_init(&t, get, give_back));
    while (i + 1 < n && count < 512) {
        int depth = in[i] % 8, j;
        const void *f[8];

        if (i + 2 + (size_t) depth > n)
            break;
        memset(f, 0, sizeof(f));
        for (j = 0; j < depth; j++) f[j] = (const void *) (uintptr_t) in[i + 2 + (size_t) j];
        for (k = 0; k < count; k++)
            if (list[k].depth == depth && list[k].thread == in[i] / 8 % 2 && !memcmp(list[k].f, f, sizeof(f)))
                break;
        if (k == count) {
            memcpy(list[k].f, f, sizeof(f));
            list[k].depth = depth;
            list[k].thread = in[i] / 8 % 2;
            list[k].weight = 0;
            count++;
        }
        list[k].weight += in[i + 1];
        total += in[i + 1];
        sample_table_add(&t, threads[in[i] / 8 % 2], f, depth, in[i + 1]);
        i += 2 + (size_t) depth;
    }
    check(t.count == count && t.total == total && t.missed == 0);
    for (i = 0; i < t.buckets; i++) {
        struct sample *s;

        for (s = t.table[i]; s != NULL; s = s->next) {
            for (k = 0; k < count; k++)
                if (list[k].depth == s->depth && threads[list[k].thread] == s->thread && !memcmp(list[k].f, s->frames, (size_t) s->depth * sizeof(void *)))
                    break;
            check(k < count && list[k].weight == s->weight);
        }
    }
    used = 0;
    out[0] = 0;
    check(sample_table_write(&t, n > 0 && in[0] & 128, name, write_, out));
    for (p = out; *p; p = strchr(p, '\n') + 1) {
        char *space = strchr(p, ' ');

        check(space != NULL && strchr(p, '\n') > space && (!strncmp(p, "main", 4) || !strncmp(p, "two:", 4)));
        written += strtoull(space + 1, NULL, 10);
    }
    check(written == total);
    sample_table_end(&t);
    check(given == 0);
    return 0;
}

#ifndef FUZZ
int main(void) {
    static uint8_t in[2000];
    int i, k;

    simple();
    for (k = 0; k < 2000; k++) {
        for (i = 0; i < (int) sizeof(in); i++) in[i] = (uint8_t) (rand() >> 7);
        LLVMFuzzerTestOneInput(in, (size_t) k);
    }
    puts("sample_table: OK");
    return 0;
}
#endif
