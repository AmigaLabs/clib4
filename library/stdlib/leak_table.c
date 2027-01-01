/*
 * $Id: leak_table.c,v 1.0 2026-12-31 00:00:00 clib4devs Exp $
 */

#include <string.h>

#include "leak_table.h"

#define FIRST_BUCKETS 1024

static size_t
bucket_of(const struct leak_table *t, const void *data) {
    uint32_t key = (uint32_t) ((uintptr_t) data >> 3);

    /* Addresses differ in a few bits only: all of them count for each bit of the result */
    key = (key ^ (key >> 15)) * 2654435761u;
    return (key ^ (key >> 16)) & (t->buckets - 1);
}

int
leak_table_init(struct leak_table *t, void *(*get)(size_t), void (*give_back)(void *)) {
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
leak_table_end(struct leak_table *t) {
    struct leak_entry *e, *next;
    size_t i;

    for (i = 0; i < t->buckets; i++) {
        for (e = t->table[i]; e != NULL; e = next) {
            next = e->next;
            t->give_back(e);
        }
    }
    t->give_back(t->table);
    memset(t, 0, sizeof(*t));
}

static void
insert(struct leak_table *t, struct leak_entry *e) {
    size_t i = bucket_of(t, e->data);

    e->next = t->table[i];
    t->table[i] = e;
}

/* Twice the buckets. Without memory it stays as it is, only slower. */
static void
grow(struct leak_table *t) {
    struct leak_entry **old = t->table, **table, *e, *next;
    size_t count = t->buckets, i;

    table = t->get(2 * count * sizeof(*table));
    if (table == NULL)
        return;
    memset(table, 0, 2 * count * sizeof(*table));
    t->table = table;
    t->buckets = 2 * count;
    for (i = 0; i < count; i++) {
        for (e = old[i]; e != NULL; e = next) {
            next = e->next;
            insert(t, e);
        }
    }
    t->give_back(old);
}

void
leak_table_add(struct leak_table *t, const void *data, size_t size, void *const *callers) {
    struct leak_entry *e = t->get(sizeof(*e));

    if (e == NULL) {
        t->missed++;
        return;
    }
    e->data = data;
    e->size = size;
    e->reachable = 0;
    memcpy(e->callers, callers, sizeof(e->callers));
    if (t->count >= 2 * t->buckets)
        grow(t);
    insert(t, e);
    t->count++;
}

void
leak_table_remove(struct leak_table *t, const void *data) {
    struct leak_entry **p, *e;

    for (p = &t->table[bucket_of(t, data)]; (e = *p) != NULL; p = &e->next) {
        if (e->data == data) {
            *p = e->next;
            t->count--;
            t->give_back(e);
            return;
        }
    }
}

/* All entries, in an array. NULL if there are none or there is no memory. */
static struct leak_entry **
all_of(const struct leak_table *t) {
    struct leak_entry **all, *e;
    size_t i, n = 0;

    if (t->count == 0 || (all = t->get(t->count * sizeof(*all))) == NULL)
        return NULL;
    for (i = 0; i < t->buckets; i++)
        for (e = t->table[i]; e != NULL; e = e->next)
            all[n++] = e;
    return all;
}

static int
by_address(const struct leak_entry *a, const struct leak_entry *b) {
    return (uintptr_t) a->data < (uintptr_t) b->data ? -1 : (uintptr_t) a->data > (uintptr_t) b->data;
}

static int
by_callers(const struct leak_entry *a, const struct leak_entry *b) {
    return memcmp(a->callers, b->callers, sizeof(a->callers));
}

/* Heap sort: no memory and no deep calls, and nothing of the C library that could allocate. */
static void
sort(struct leak_entry **v, size_t n, int (*order)(const struct leak_entry *, const struct leak_entry *)) {
    size_t start = n / 2, end = n, i, child;
    struct leak_entry *x;

    while (end > 1) {
        if (start > 0)
            x = v[--start];
        else {
            x = v[--end];
            v[end] = v[0];
        }
        for (i = start; (child = 2 * i + 1) < end; i = child) {
            if (child + 1 < end && order(v[child], v[child + 1]) < 0)
                child++;
            if (order(x, v[child]) >= 0)
                break;
            v[i] = v[child];
        }
        v[i] = x;
    }
}

/* The entry ADDRESS points into, its start or any byte of it. V is in order. */
static struct leak_entry *
entry_at(struct leak_entry **v, size_t n, uintptr_t address) {
    size_t low = 0, high = n;

    /* The last one that does not begin after it */
    while (low < high) {
        size_t middle = low + (high - low) / 2;

        if ((uintptr_t) v[middle]->data <= address)
            low = middle + 1;
        else
            high = middle;
    }
    if (low == 0 || address - (uintptr_t) v[low - 1]->data >= v[low - 1]->size)
        return NULL;
    return v[low - 1];
}

int
leak_table_mark(struct leak_table *t, const struct leak_area *areas, size_t count) {
    struct leak_entry **all, **waiting;
    size_t n = t->count, waits = 0, i = 0;

    if (n == 0)
        return 1;
    all = all_of(t);
    waiting = t->get(n * sizeof(*waiting));
    if (all == NULL || waiting == NULL) {
        if (all != NULL)
            t->give_back(all);
        if (waiting != NULL)
            t->give_back(waiting);
        return 0;
    }
    sort(all, n, by_address);

    /* The areas, and after them each allocation that was found */
    while (i < count || waits > 0) {
        uintptr_t word, end;

        if (i < count) {
            word = (uintptr_t) areas[i].start;
            end = word + areas[i].length;
            i++;
        } else {
            word = (uintptr_t) waiting[--waits]->data;
            end = word + waiting[waits]->size;
        }
        word = (word + sizeof(void *) - 1) & ~(uintptr_t) (sizeof(void *) - 1);
        for (; word < end && end - word >= sizeof(void *); word += sizeof(void *)) {
            struct leak_entry *e = entry_at(all, n, *(const uintptr_t *) word);

            if (e != NULL && !e->reachable) {
                e->reachable = 1;
                waiting[waits++] = e;
            }
        }
    }
    t->give_back(waiting);
    t->give_back(all);
    return 1;
}

struct leak_group *
leak_table_groups(const struct leak_table *t, int reachable, size_t *count) {
    struct leak_entry **all;
    struct leak_group *groups, x;
    size_t i, n = 0, used = 0, k;

    *count = t->count;
    all = all_of(t);
    if (all == NULL)
        return NULL;
    for (i = 0; i < t->count; i++)
        if (!all[i]->reachable == !reachable)
            all[n++] = all[i];
    *count = n;
    groups = n > 0 ? t->get(n * sizeof(*groups)) : NULL;
    if (groups != NULL) {
        sort(all, n, by_callers);
        for (i = 0; i < n; i++) {
            if (used == 0 || memcmp(groups[used - 1].callers, all[i]->callers, sizeof(all[i]->callers)) != 0) {
                groups[used].callers = all[i]->callers;
                groups[used].count = 0;
                groups[used].bytes = 0;
                used++;
            }
            groups[used - 1].count++;
            groups[used - 1].bytes += all[i]->size;
        }
        /* There are few of them, as a rule */
        for (i = 1; i < used; i++) {
            x = groups[i];
            for (k = i; k > 0 && groups[k - 1].bytes < x.bytes; k--)
                groups[k] = groups[k - 1];
            groups[k] = x;
        }
        *count = used;
    }
    t->give_back(all);
    return groups;
}
