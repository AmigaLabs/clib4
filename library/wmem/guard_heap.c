/*
 * $Id: guard_heap.c,v 1.0 2026-12-31 00:00:00 clib4devs Exp $
 */

#include <string.h>

#include "guard_heap.h"

#define FIRST_BUCKETS 1024

static size_t
bucket_of(const struct guard_heap *heap, const void *data) {
    uint32_t key = (uint32_t) ((uintptr_t) data >> 4);

    /* Addresses differ in a few bits only: all of them count for each bit of the result */
    key = (key ^ (key >> 15)) * 2654435761u;
    return (key ^ (key >> 16)) & (heap->buckets - 1);
}

static struct guard_block *
find(const struct guard_heap *heap, const void *data) {
    struct guard_block *b;

    for (b = heap->table[bucket_of(heap, data)]; b != NULL; b = b->next)
        if (b->data == data)
            return b;
    return NULL;
}

static void
insert(struct guard_heap *heap, struct guard_block *b) {
    size_t i = bucket_of(heap, b->data);

    b->next = heap->table[i];
    heap->table[i] = b;
}

/* Twice the buckets. Without memory it stays as it is, only slower. */
static void
grow(struct guard_heap *heap) {
    struct guard_block **old = heap->table, **table, *b, *next;
    size_t count = heap->buckets, i;

    table = heap->system->node_get(2 * count * sizeof(*table));
    if (table == NULL)
        return;
    memset(table, 0, 2 * count * sizeof(*table));
    heap->table = table;
    heap->buckets = 2 * count;
    for (i = 0; i < count; i++) {
        for (b = old[i]; b != NULL; b = next) {
            next = b->next;
            insert(heap, b);
        }
    }
    heap->system->node_free(old);
}

/* The one freed first: its pages go back to the system. */
static void
release_oldest(struct guard_heap *heap) {
    struct guard_block *b = heap->oldest, **p;

    heap->oldest = b->newer;
    if (heap->oldest == NULL)
        heap->newest = NULL;
    heap->kept -= b->length;
    heap->blocks--;
    for (p = &heap->table[bucket_of(heap, b->data)]; *p != b; p = &(*p)->next)
        ;
    *p = b->next;
    heap->system->open(b->pages, b->length);
    heap->system->give_back(b->pages, b->length);
    heap->system->node_free(b);
}

int
guard_heap_init(struct guard_heap *heap, const struct guard_system *system, int before, size_t keep) {
    memset(heap, 0, sizeof(*heap));
    heap->system = system;
    heap->before = before;
    heap->keep = keep;
    heap->buckets = FIRST_BUCKETS;
    heap->table = system->node_get(FIRST_BUCKETS * sizeof(*heap->table));
    if (heap->table == NULL)
        return 0;
    memset(heap->table, 0, FIRST_BUCKETS * sizeof(*heap->table));
    return 1;
}

void
guard_heap_end(struct guard_heap *heap) {
    size_t i;

    /* Those that are kept are in the table too */
    for (i = 0; i < heap->buckets; i++) {
        struct guard_block *b = heap->table[i], *next;

        for (; b != NULL; b = next) {
            next = b->next;
            heap->system->open(b->pages, b->length);
            heap->system->give_back(b->pages, b->length);
            heap->system->node_free(b);
        }
    }
    heap->system->node_free(heap->table);
    memset(heap, 0, sizeof(*heap));
}

void *
guard_heap_alloc(struct guard_heap *heap, size_t size, size_t alignment) {
    size_t step = alignment > GUARD_PAGE ? alignment : GUARD_PAGE;
    size_t room, length;
    struct guard_block *b;
    char *first;

    if (size > SIZE_MAX - 2 * step)
        return NULL;
    room = (size + step - 1) & ~(step - 1);
    if (room == 0)
        room = step;
    length = room + (heap->before ? step : GUARD_PAGE);

    b = heap->system->node_get(sizeof(*b));
    if (b == NULL)
        return NULL;
    memset(b, 0, sizeof(*b));
    while ((b->pages = heap->system->get(length, step)) == NULL) {
        /* What is kept is memory too */
        if (heap->oldest == NULL) {
            heap->system->node_free(b);
            return NULL;
        }
        release_oldest(heap);
    }
    b->length = length;
    b->size = size;
    if (heap->before) {
        first = b->pages + step;
        b->data = first;
    } else {
        first = b->pages;
        b->data = first + ((room - size) & ~(alignment - 1));
    }
    memset(first, GUARD_MARGIN, room);
    memset(b->data, GUARD_NEW, size);
    /* With a large alignment there is more before it than the page */
    heap->system->close(heap->before ? b->pages : first + room, length - room);
    heap->system->callers(b->allocated_by, GUARD_FRAMES);

    if (heap->blocks >= 2 * heap->buckets)
        grow(heap);
    insert(heap, b);
    heap->blocks++;
    heap->in_use += length;
    heap->in_use_count++;
    return b->data;
}

/* The first byte of the margins that is not as it was, or NULL. */
static const char *
margin_written(const struct guard_heap *heap, const struct guard_block *b) {
    size_t step = heap->before ? (size_t) (b->data - b->pages) : GUARD_PAGE;
    const char *from = heap->before ? b->data : b->pages;
    const char *end = from + (b->length - step);
    const char *p;

    for (p = from; p < b->data; p++)
        if (*(const unsigned char *) p != GUARD_MARGIN)
            return p;
    for (p = b->data + b->size; p < end; p++)
        if (*(const unsigned char *) p != GUARD_MARGIN)
            return p;
    return NULL;
}

enum guard_error
guard_heap_free(struct guard_heap *heap, void *data, const struct guard_block **block, const char **at) {
    struct guard_block *b = find(heap, data);

    *at = NULL;
    *block = b;
    if (b == NULL) {
        *block = guard_heap_at(heap, data);
        return GUARD_UNKNOWN;
    }
    if (b->freed)
        return GUARD_TWICE;

    *at = margin_written(heap, b);
    b->freed = 1;
    heap->system->callers(b->freed_by, GUARD_FRAMES);
    heap->system->close(b->pages, b->length);
    heap->in_use -= b->length;
    heap->in_use_count--;
    heap->kept += b->length;
    if (heap->newest != NULL)
        heap->newest->newer = b;
    else
        heap->oldest = b;
    heap->newest = b;
    /* This one stays in any case: the caller may look at it */
    while (heap->kept > heap->keep && heap->oldest != b)
        release_oldest(heap);
    return *at != NULL ? GUARD_WRITTEN : GUARD_OK;
}

const struct guard_block *
guard_heap_find(const struct guard_heap *heap, const void *data) {
    const struct guard_block *b = find(heap, data);

    return b != NULL && !b->freed ? b : NULL;
}

const struct guard_block *
guard_heap_at(const struct guard_heap *heap, const void *address) {
    const struct guard_block *b;
    size_t i;

    for (i = 0; i < heap->buckets; i++)
        for (b = heap->table[i]; b != NULL; b = b->next)
            if ((uintptr_t) address - (uintptr_t) b->pages < b->length)
                return b;
    return NULL;
}

const struct guard_block *
guard_heap_written(const struct guard_heap *heap, const char **at) {
    const struct guard_block *b;
    size_t i;

    for (i = 0; i < heap->buckets; i++)
        for (b = heap->table[i]; b != NULL; b = b->next)
            if (!b->freed && (*at = margin_written(heap, b)) != NULL)
                return b;
    return NULL;
}
