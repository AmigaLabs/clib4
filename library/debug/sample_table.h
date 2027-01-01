/*
 * $Id: sample_table.h,v 1.0 2026-12-31 00:00:00 clib4devs Exp $
 *
 * What the sampling profiler (sampler.c) collects: how long a program was seen with each stack of calls. No AmigaOS in
 * here. One task uses a table at a time.
 */

#ifndef _SAMPLE_TABLE_H
#define _SAMPLE_TABLE_H

#include <stddef.h>
#include <stdint.h>

#define SAMPLE_DEPTH 48 /* calls that are kept of a stack, from the innermost */

struct sample {
    struct sample *next;  /* in its bucket */
    uint64_t weight;
    const char *thread;   /* the pointer counts, not the text */
    int depth;
    const void *frames[]; /* the innermost first */
};

struct sample_table {
    void *(*get)(size_t size);
    void (*give_back)(void *memory);
    struct sample **table;
    size_t buckets;  /* a power of two */
    size_t count;
    uint64_t total;  /* of all weights, also of those that are missed */
    uint64_t missed; /* weight that is not in the table, for want of memory */
};

int sample_table_init(struct sample_table *t, void *(*get)(size_t), void (*give_back)(void *));
void sample_table_end(struct sample_table *t);
/* Frames beyond SAMPLE_DEPTH are left out. */
void sample_table_add(struct sample_table *t, const char *thread, const void *const *frames, int depth, uint64_t weight);

/*
 * Writes a line for each stack: "thread;outermost;...;innermost weight", as flame graph tools read it.
 *
 * NAME gives the text for an address, which has to stay: the same pointer for the same function. It may be NULL, then
 * the frame is left out. CALLER_KNOWN: frames[1] is not from the stack but the link register. That is the caller if the
 * innermost function did not save it, and else it points to the innermost function itself, or is there twice.
 * Returns 0 if there was no memory.
 */
int sample_table_write(const struct sample_table *t, int caller_known, const char *(*name)(void *context, const void *address),
                       void (*write)(void *context, const char *text, size_t length), void *context);

#endif /* _SAMPLE_TABLE_H */
