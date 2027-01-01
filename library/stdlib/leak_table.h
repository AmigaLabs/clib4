/*
 * $Id: leak_table.h,v 1.0 2026-12-31 00:00:00 clib4devs Exp $
 *
 * Which allocations a program has, and who made them: for the report of what
 * it did not free (CLIB4_LEAK_CHECK). No AmigaOS in here; the caller does the
 * locking and gives the memory for the table, which must not be the memory
 * that is watched.
 */

#ifndef _LEAK_TABLE_H
#define _LEAK_TABLE_H

#include <stddef.h>
#include <stdint.h>

#define LEAK_FRAMES 10

struct leak_entry {
    struct leak_entry *next; /* in its bucket */
    const char *data;
    size_t size;
    int reachable;
    void *callers[LEAK_FRAMES];
};

/* Allocations by the same callers */
struct leak_group {
    void *const *callers;
    size_t count, bytes;
};

struct leak_table {
    void *(*get)(size_t size);
    void (*give_back)(void *memory);
    struct leak_entry **table;
    size_t buckets; /* a power of two */
    size_t count;
    size_t missed;  /* not noted, for want of memory */
};

int leak_table_init(struct leak_table *t, void *(*get)(size_t), void (*give_back)(void *));
void leak_table_end(struct leak_table *t);
void leak_table_add(struct leak_table *t, const void *data, size_t size, void *const *callers);
/* Nothing happens if it is not there: it was made before the watch began. */
void leak_table_remove(struct leak_table *t, const void *data);

/* Marks what can still be reached: a pointer into it lies in one of the COUNT areas, or in an allocation that is
 * reached itself. Nonzero, or 0 without memory: then nothing is marked. */
struct leak_area {
    const void *start;
    size_t length;
};
int leak_table_mark(struct leak_table *t, const struct leak_area *areas, size_t count);

/* The allocations with this mark by their callers, most bytes first. *COUNT groups, to be given back with give_back;
 * NULL if there are none, or no memory (*COUNT is not 0 then). */
struct leak_group *leak_table_groups(const struct leak_table *t, int reachable, size_t *count);

#endif /* _LEAK_TABLE_H */
