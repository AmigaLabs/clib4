/*
 * $Id: sample_table.c,v 1.0 2026-12-31 00:00:00 clib4devs Exp $
 */

#include <string.h>

#include "sample_table.h"

#define FIRST_BUCKETS 256

static uint32_t
mix(uint32_t key, const void *p) {
    key = (key ^ (uint32_t) (uintptr_t) p) * 2654435761u;
    return key ^ (key >> 15);
}

static size_t
bucket_of(const struct sample_table *t, const char *thread, const void *const *frames, int depth) {
    uint32_t key = mix(0, thread);
    int i;

    for (i = 0; i < depth; i++)
        key = mix(key, frames[i]);
    return key & (t->buckets - 1);
}

int
sample_table_init(struct sample_table *t, void *(*get)(size_t), void (*give_back)(void *)) {
    memset(t, 0, sizeof(*t));
    t->get = get;
    t->give_back = give_back;
    t->buckets = FIRST_BUCKETS;
    t->table = get(FIRST_BUCKETS * sizeof(*t->table));
    if (t->table == NULL)
        return 0;
    memset(t->table, 0, FIRST_BUCKETS * sizeof(*t->table));
    return 1;
}

void
sample_table_end(struct sample_table *t) {
    struct sample *s, *next;
    size_t i;

    for (i = 0; i < t->buckets; i++) {
        for (s = t->table[i]; s != NULL; s = next) {
            next = s->next;
            t->give_back(s);
        }
    }
    t->give_back(t->table);
    memset(t, 0, sizeof(*t));
}

/* Twice the buckets. Without memory it stays as it is, only slower. */
static void
grow(struct sample_table *t) {
    struct sample **old = t->table, **table, *s, *next;
    size_t count = t->buckets, i, k;

    table = t->get(2 * count * sizeof(*table));
    if (table == NULL)
        return;
    memset(table, 0, 2 * count * sizeof(*table));
    t->table = table;
    t->buckets = 2 * count;
    for (i = 0; i < count; i++) {
        for (s = old[i]; s != NULL; s = next) {
            next = s->next;
            k = bucket_of(t, s->thread, s->frames, s->depth);
            s->next = table[k];
            table[k] = s;
        }
    }
    t->give_back(old);
}

void
sample_table_add(struct sample_table *t, const char *thread, const void *const *frames, int depth, uint64_t weight) {
    struct sample *s;
    size_t i, bytes;

    if (depth > SAMPLE_DEPTH)
        depth = SAMPLE_DEPTH;
    bytes = (size_t) depth * sizeof(*frames);
    t->total += weight;
    i = bucket_of(t, thread, frames, depth);
    for (s = t->table[i]; s != NULL; s = s->next) {
        if (s->thread == thread && s->depth == depth && memcmp(s->frames, frames, bytes) == 0) {
            s->weight += weight;
            return;
        }
    }
    s = t->get(sizeof(*s) + bytes);
    if (s == NULL) {
        t->missed += weight;
        return;
    }
    s->weight = weight;
    s->thread = thread;
    s->depth = depth;
    memcpy(s->frames, frames, bytes);
    if (t->count >= 2 * t->buckets) {
        grow(t);
        i = bucket_of(t, thread, frames, depth);
    }
    s->next = t->table[i];
    t->table[i] = s;
    t->count++;
}

/* Two characters have a meaning in the lines: they are replaced. */
static void
put(void (*write)(void *, const char *, size_t), void *context, const char *text) {
    size_t n;

    while (*text != '\0') {
        n = strcspn(text, "; \n");
        if (n > 0)
            write(context, text, n);
        text += n;
        if (*text != '\0') {
            write(context, *text == ';' ? ":" : "_", 1);
            text++;
        }
    }
}

static void
put_number(void (*write)(void *, const char *, size_t), void *context, uint64_t value) {
    char digits[21];
    size_t i = sizeof(digits);

    digits[--i] = '\n';
    do
        digits[--i] = (char) ('0' + value % 10);
    while ((value /= 10) != 0);
    write(context, " ", 1);
    write(context, digits + i, sizeof(digits) - i);
}

int
sample_table_write(const struct sample_table *t, int caller_known, const char *(*name)(void *context, const void *address),
                   void (*write)(void *context, const char *text, size_t length), void *context) {
    struct sample_table functions;
    const struct sample *s;
    size_t i;
    int k;

    /* Many addresses are one function: the same once more, with the names in place of the addresses */
    if (!sample_table_init(&functions, t->get, t->give_back))
        return 0;
    for (i = 0; i < t->buckets; i++) {
        for (s = t->table[i]; s != NULL; s = s->next) {
            const void *names[SAMPLE_DEPTH];
            int n = 0;

            for (k = 0; k < s->depth; k++) {
                const char *text = name(context, s->frames[k]);

                if (k == 1 && caller_known && s->depth > 1) {
                    const char *inner = name(context, s->frames[0]);
                    const char *outer = s->depth > 2 ? name(context, s->frames[2]) : NULL;

                    if (text == inner || text == outer)
                        continue;
                }
                if (text != NULL)
                    names[n++] = text;
            }
            sample_table_add(&functions, s->thread, names, n, s->weight);
        }
    }
    for (i = 0; i < functions.buckets; i++) {
        for (s = functions.table[i]; s != NULL; s = s->next) {
            put(write, context, s->thread);
            for (k = s->depth - 1; k >= 0; k--) {
                write(context, ";", 1);
                put(write, context, s->frames[k]);
            }
            put_number(write, context, s->weight);
        }
    }
    i = functions.missed == 0;
    sample_table_end(&functions);
    return (int) i;
}
