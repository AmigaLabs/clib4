/*
 * The lock order checker's tables and search, without any system call.
 * See lock_order.h.
 */
#include <stdio.h>
#include <string.h>

#include "lock_order.h"

#define NONE 0xffff
#define ALIGNED(n) (((n) + 15) & ~(size_t) 15)

/* A lock is here only while somebody holds it, an order has it, or a report named it. */
struct lock {
    uintptr_t address;
    uint32_t serial; /* never used again, unlike the address; 0: none yet */
    uint32_t seen;   /* by the search with this number */
    uint16_t next;   /* in its hash chain, or the free list */
    uint16_t out, in;
    uint16_t holds;
    uint8_t flags;    /* LO_RWLOCK */
    uint8_t reported; /* 1 << enum lo_kind */
};

/* A thread's holds are in one hash chain, in the order they were taken. */
struct hold {
    uintptr_t thread;
    uint32_t count;
    uint32_t order;
    uint16_t next;
    uint16_t lock;
    uint8_t read;
    struct lo_place at;
};

/* A lock as a gate: its serial, and whether it was only read-locked */
#define GATE(serial, read) ((serial) << 1 | (read))

/* "to" was taken while "from" was held; the two modes are part of its identity. */
struct edge {
    uint16_t next, next_out, next_in;
    uint16_t from, to;
    uint8_t from_read, to_read;
    uint8_t before_depth;
    uint8_t gates;
    uint32_t gate[LO_GATES]; /* held every time, "from" among them */
    struct lo_place at;
    void *before[LO_STACK];
};

struct lock_order {
    struct lo_limits max;
    struct lock *locks;
    struct hold *holds;
    struct edge *edges;
    struct lo_report *reports;
    uint16_t *lock_hash, *hold_hash, *edge_hash, *queue;
    uint16_t free_lock, free_hold, free_edge;
    uint32_t serial, order, search;
    unsigned reported, limits_said, given, used;
    int lost; /* a hold was not recorded */
    /* The search */
    unsigned work;
    int cut; /* stopped at the length it was allowed */
    uint16_t path[LO_CYCLE_MAX];
};

size_t
__lock_order_size(const struct lo_limits *max) {
    return ALIGNED(sizeof(struct lock_order)) + ALIGNED(max->locks * sizeof(struct lock)) +
           ALIGNED(max->holds * sizeof(struct hold)) + ALIGNED(max->edges * sizeof(struct edge)) +
           ALIGNED((max->reports + LO_KINDS - LO_FULL_LOCKS) * sizeof(struct lo_report)) +
           ALIGNED((2 * max->locks + max->holds + max->edges) * sizeof(uint16_t));
}

struct lock_order *
__lock_order_init(void *memory, const struct lo_limits *max) {
    struct lock_order *lo = memory;
    char *at = memory;
    unsigned i;

    lo->max = *max;
    at += ALIGNED(sizeof(*lo));
    lo->locks = (struct lock *) at;
    at += ALIGNED(max->locks * sizeof(struct lock));
    lo->holds = (struct hold *) at;
    at += ALIGNED(max->holds * sizeof(struct hold));
    lo->edges = (struct edge *) at;
    at += ALIGNED(max->edges * sizeof(struct edge));
    lo->reports = (struct lo_report *) at;
    at += ALIGNED((max->reports + LO_KINDS - LO_FULL_LOCKS) * sizeof(struct lo_report));
    lo->lock_hash = (uint16_t *) at;
    lo->queue = lo->lock_hash + max->locks;
    lo->hold_hash = lo->queue + max->locks;
    lo->edge_hash = lo->hold_hash + max->holds;
    for (i = 0; i < max->locks; i++) {
        lo->lock_hash[i] = NONE;
        lo->locks[i].next = (uint16_t) (i + 1 < max->locks ? i + 1 : NONE);
    }
    for (i = 0; i < max->holds; i++) {
        lo->hold_hash[i] = NONE;
        lo->holds[i].next = (uint16_t) (i + 1 < max->holds ? i + 1 : NONE);
    }
    for (i = 0; i < max->edges; i++) {
        lo->edge_hash[i] = NONE;
        lo->edges[i].next = (uint16_t) (i + 1 < max->edges ? i + 1 : NONE);
    }
    return lo;
}

static uint16_t *
hash_of(uint16_t *table, unsigned size, uintptr_t key) {
    return &table[((uint32_t) (key >> 2) * 2654435761u >> 8) % size];
}

/* ---- reports ---- */

static void
say_limit(struct lock_order *lo, enum lo_kind kind) {
    if (lo->limits_said & 1u << kind)
        return;
    lo->limits_said |= 1u << kind;
    lo->reports[lo->used++].kind = kind;
}

static struct lo_report *
new_report(struct lock_order *lo, enum lo_kind kind, unsigned steps) {
    struct lo_report *r;

    if (lo->reported == lo->max.reports)
        return NULL;
    r = &lo->reports[lo->used++];
    r->kind = kind;
    r->steps = steps;
    if (++lo->reported == lo->max.reports)
        say_limit(lo, LO_FULL_REPORTS);
    return r;
}

const struct lo_report *
__lock_order_next(struct lock_order *lo) {
    return lo->given < lo->used ? &lo->reports[lo->given++] : NULL;
}

/* ---- locks ---- */

static uint16_t
find_lock(struct lock_order *lo, uintptr_t address) {
    uint16_t i;

    for (i = *hash_of(lo->lock_hash, lo->max.locks, address); i != NONE; i = lo->locks[i].next)
        if (lo->locks[i].address == address)
            break;
    return i;
}

static uint16_t
get_lock(struct lock_order *lo, uintptr_t address, unsigned flags) {
    uint16_t i = find_lock(lo, address), *head;
    struct lock *l;

    if (i != NONE)
        return i;
    i = lo->free_lock;
    if (i == NONE) {
        say_limit(lo, LO_FULL_LOCKS);
        return NONE;
    }
    l = &lo->locks[i];
    lo->free_lock = l->next;
    head = hash_of(lo->lock_hash, lo->max.locks, address);
    l->address = address;
    l->serial = 0;
    l->next = *head;
    *head = i;
    l->out = l->in = NONE;
    l->holds = 0;
    l->flags = flags & LO_RWLOCK;
    return i;
}

/* Gives the lock's entry back if nothing needs it. */
static void
drop_lock(struct lock_order *lo, uint16_t i) {
    struct lock *l = &lo->locks[i];
    uint16_t *p;

    if (l->holds != 0 || l->out != NONE || l->in != NONE || l->reported)
        return;
    for (p = hash_of(lo->lock_hash, lo->max.locks, l->address); *p != i; p = &lo->locks[*p].next)
        ;
    *p = l->next;
    l->next = lo->free_lock;
    lo->free_lock = i;
}

static uint32_t
serial_of(struct lock_order *lo, uint16_t i) {
    if (lo->locks[i].serial == 0)
        lo->locks[i].serial = ++lo->serial;
    return lo->locks[i].serial;
}

/* ---- holds ---- */

static uint16_t *
holds_of(struct lock_order *lo, uintptr_t thread) {
    return hash_of(lo->hold_hash, lo->max.holds, thread);
}

/* The link that leads to the thread's hold of the lock; it has NONE if there is none. */
static uint16_t *
find_hold(struct lock_order *lo, uintptr_t thread, uint16_t lock) {
    uint16_t *p;

    for (p = holds_of(lo, thread); *p != NONE; p = &lo->holds[*p].next)
        if (lo->holds[*p].thread == thread && lo->holds[*p].lock == lock)
            break;
    return p;
}

static void
drop_hold(struct lock_order *lo, uint16_t *link) {
    uint16_t i = *link;
    struct hold *h = &lo->holds[i];

    *link = h->next;
    h->next = lo->free_hold;
    lo->free_hold = i;
    lo->locks[h->lock].holds--;
}

/* Who has held the lock longest: any other may still be waiting for it. */
static const struct hold *
holder(struct lock_order *lo, uint16_t lock) {
    const struct hold *best = NULL;
    unsigned i;
    uint16_t h;

    for (i = 0; lo->locks[lock].holds != 0 && i < lo->max.holds; i++)
        for (h = lo->hold_hash[i]; h != NONE; h = lo->holds[h].next)
            if (lo->holds[h].lock == lock && (best == NULL || (int32_t) (lo->holds[h].order - best->order) < 0))
                best = &lo->holds[h];
    return best;
}

/* A report about one lock: one of each kind for a lock */
static void
report_lock(struct lock_order *lo, enum lo_kind kind, const struct lo_place *at, uint16_t i, const struct hold *before,
            const struct hold *other) {
    struct lock *l = &lo->locks[i];
    struct lo_report *r;

    if (l->reported & 1u << kind)
        return;
    l->reported |= (uint8_t) (1u << kind);
    r = new_report(lo, kind, other != NULL ? 2 : 1);
    if (r == NULL)
        return;
    r->step[0].to = l->address;
    r->step[0].to_flags = l->flags;
    r->step[0].at = *at;
    if (before != NULL) {
        r->step[0].before_depth = (uint8_t) before->at.depth;
        memcpy(r->step[0].before, before->at.stack, sizeof(before->at.stack));
    }
    if (other != NULL)
        r->step[1].at = other->at;
}

/* ---- the graph ---- */

static uint16_t *
edges_of(struct lock_order *lo, uint16_t from, uint16_t to) {
    return hash_of(lo->edge_hash, lo->max.edges, ((uintptr_t) from << 17) + ((uintptr_t) to << 2));
}

static void
drop_edge(struct lock_order *lo, uint16_t i) {
    struct edge *e = &lo->edges[i];
    uint16_t *p;

    for (p = edges_of(lo, e->from, e->to); *p != i; p = &lo->edges[*p].next)
        ;
    *p = e->next;
    for (p = &lo->locks[e->from].out; *p != i; p = &lo->edges[*p].next_out)
        ;
    *p = e->next_out;
    for (p = &lo->locks[e->to].in; *p != i; p = &lo->edges[*p].next_in)
        ;
    *p = e->next_in;
    e->next = lo->free_edge;
    lo->free_edge = i;
}

/* Could two threads be at these two steps at once? Not if both hold the same lock. */
static int
together(const struct edge *a, const struct edge *b) {
    unsigned i, j;

    for (i = 0; i < a->gates; i++)
        for (j = 0; j < b->gates; j++)
            if (a->gate[i] >> 1 == b->gate[j] >> 1 && !(a->gate[i] & b->gate[j] & 1))
                return 0;
    return 1;
}

static int
known_cycle(struct lock_order *lo, unsigned n) {
    unsigned r, turn, i;

    for (r = 0; r < lo->used; r++) {
        if (lo->reports[r].kind != LO_CYCLE || lo->reports[r].steps != n)
            continue;
        for (turn = 0; turn < n; turn++) {
            for (i = 0; i < n; i++)
                if (lo->reports[r].step[(i + turn) % n].to_serial != lo->locks[lo->edges[lo->path[i]].to].serial)
                    break;
            if (i == n)
                return 1;
        }
    }
    return 0;
}

/* Continues path[0..n-1] to a cycle of exactly "length" steps that was not reported yet. */
static int
extend(struct lock_order *lo, unsigned n, unsigned length) {
    const struct edge *first = &lo->edges[lo->path[0]], *last = &lo->edges[lo->path[n - 1]], *e;
    uint16_t i;
    unsigned k;

    for (i = lo->locks[last->to].out; i != NONE; i = e->next_out) {
        e = &lo->edges[i];
        if (lo->locks[e->to].seen != lo->search)
            continue; /* does not lead back */
        if (lo->work == 0)
            return 0;
        lo->work--;
        if (last->to_read && e->from_read)
            continue; /* a reader does not wait for a reader */
        if (e->to == first->from) {
            if (n + 1 != length || (e->to_read && first->from_read))
                continue;
        } else if (n + 1 == length) {
            lo->cut = 1;
            continue;
        }
        for (k = 0; k < n; k++)
            if (lo->edges[lo->path[k]].to == e->to || !together(&lo->edges[lo->path[k]], e))
                break;
        if (k < n)
            continue;
        lo->path[n] = i;
        if (e->to == first->from) {
            if (!known_cycle(lo, length))
                return 1;
        } else if (extend(lo, n + 1, length))
            return 1;
    }
    return 0;
}

/* Reports the shortest cycle through a new edge, or one that has lost a gate. */
static void
search_cycle(struct lock_order *lo, uint16_t start) {
    const struct edge *e = &lo->edges[start];
    unsigned head = 0, tail = 0, length, i;
    struct lo_report *r;
    uint16_t k;

    /* Which locks lead to the one the cycle has to come back to? */
    lo->search++;
    lo->locks[e->from].seen = lo->search;
    lo->queue[tail++] = e->from;
    while (head < tail)
        for (k = lo->locks[lo->queue[head++]].in; k != NONE; k = lo->edges[k].next_in) {
            struct lock *l = &lo->locks[lo->edges[k].from];

            if (l->seen != lo->search) {
                l->seen = lo->search;
                lo->queue[tail++] = lo->edges[k].from;
            }
        }
    if (lo->locks[e->to].seen != lo->search)
        return;

    lo->path[0] = start;
    lo->work = lo->max.search;
    for (length = 2; length <= LO_CYCLE_MAX; length++) {
        lo->cut = 0;
        if (extend(lo, 1, length))
            break;
        if (lo->work == 0 || (lo->cut && length == LO_CYCLE_MAX)) {
            say_limit(lo, LO_FULL_SEARCH);
            return;
        }
        if (!lo->cut)
            return;
    }
    r = new_report(lo, LO_CYCLE, length);
    if (r == NULL)
        return;
    for (i = 0; i < length; i++) {
        struct lo_step *s = &r->step[i];

        e = &lo->edges[lo->path[i]];
        s->from = lo->locks[e->from].address;
        s->to = lo->locks[e->to].address;
        s->from_serial = lo->locks[e->from].serial;
        s->to_serial = lo->locks[e->to].serial;
        s->from_flags = lo->locks[e->from].flags | e->from_read;
        s->to_flags = lo->locks[e->to].flags | e->to_read;
        s->at = e->at;
        s->before_depth = e->before_depth;
        memcpy(s->before, e->before, sizeof(s->before));
    }
}

/* The thread takes "to" with what it holds; h is one of these holds. */
static void
add_edge(struct lock_order *lo, const struct hold *h, uint16_t to, uint8_t to_read, const struct lo_place *at) {
    uint16_t *head = edges_of(lo, h->lock, to), i, k;
    struct edge *e;
    unsigned n, kept = 0;

    for (i = *head; i != NONE; i = e->next) {
        e = &lo->edges[i];
        if (e->from == h->lock && e->to == to && e->from_read == h->read && e->to_read == to_read)
            break;
    }
    if (i != NONE) {
        /* Keep the gates that are held this time too. */
        uint32_t gate[LO_GATES];

        e = &lo->edges[i];
        for (n = 0; n < e->gates; n++)
            for (k = *holds_of(lo, h->thread); k != NONE; k = lo->holds[k].next)
                if (lo->holds[k].thread == h->thread && lo->locks[lo->holds[k].lock].serial == e->gate[n] >> 1)
                    gate[kept++] = e->gate[n] | lo->holds[k].read;
        if (kept == e->gates && memcmp(gate, e->gate, kept * sizeof(gate[0])) == 0)
            return;
        memcpy(e->gate, gate, kept * sizeof(gate[0]));
    } else {
        i = lo->free_edge;
        if (i == NONE) {
            say_limit(lo, LO_FULL_EDGES);
            return;
        }
        e = &lo->edges[i];
        lo->free_edge = e->next;
        e->from = h->lock;
        e->to = to;
        e->from_read = h->read;
        e->to_read = to_read;
        e->next = *head;
        *head = i;
        e->next_out = lo->locks[e->from].out;
        lo->locks[e->from].out = i;
        e->next_in = lo->locks[to].in;
        lo->locks[to].in = i;
        serial_of(lo, to);
        e->gate[kept++] = GATE(serial_of(lo, h->lock), h->read);
        for (k = *holds_of(lo, h->thread); k != NONE && kept < LO_GATES; k = lo->holds[k].next)
            if (lo->holds[k].thread == h->thread && lo->holds[k].lock != h->lock)
                e->gate[kept++] = GATE(serial_of(lo, lo->holds[k].lock), lo->holds[k].read);
    }
    e->gates = (uint8_t) kept;
    e->at = *at;
    e->before_depth = (uint8_t) h->at.depth;
    memcpy(e->before, h->at.stack, sizeof(e->before));
    if (lo->reported < lo->max.reports)
        search_cycle(lo, i);
}

/* ---- what the threads do ---- */

void
__lock_order_taken(struct lock_order *lo, uintptr_t thread, const struct lo_place *at, uintptr_t address, unsigned flags) {
    uint16_t lock = get_lock(lo, address, flags), *link, i;
    const uint8_t read = flags & LO_READ;
    struct hold *h;

    if (lock == NONE) {
        lo->lost = 1;
        return;
    }
    link = find_hold(lo, thread, lock);
    if (*link != NONE) {
        h = &lo->holds[*link];
        if (!(flags & LO_TRY) && ((flags & LO_HANGS) || (h->read && !read)))
            report_lock(lo, LO_RELOCK, at, lock, h, NULL);
        h->count++;
        return;
    }
    if (flags & LO_MINE) { /* as in __lock_order_released() */
        drop_lock(lo, lock);
        return;
    }
    if (!(flags & LO_TRY))
        for (i = *holds_of(lo, thread); i != NONE; i = lo->holds[i].next)
            if (lo->holds[i].thread == thread)
                add_edge(lo, &lo->holds[i], lock, read, at);
    i = lo->free_hold;
    if (i == NONE) {
        say_limit(lo, LO_FULL_HOLDS);
        lo->lost = 1;
        drop_lock(lo, lock);
        return;
    }
    h = &lo->holds[i];
    lo->free_hold = h->next;
    h->thread = thread;
    h->lock = lock;
    h->count = 1;
    h->order = ++lo->order;
    h->read = read;
    h->at = *at;
    h->next = NONE;
    *link = i; /* the end of the chain */
    lo->locks[lock].holds++;
}

static void
release(struct lock_order *lo, uint16_t *link) {
    const uint16_t lock = lo->holds[*link].lock;

    if (--lo->holds[*link].count != 0)
        return;
    drop_hold(lo, link);
    drop_lock(lo, lock);
}

void
__lock_order_released(struct lock_order *lo, uintptr_t thread, const struct lo_place *at, uintptr_t address, unsigned flags) {
    uint16_t lock = find_lock(lo, address), *link;
    const struct hold *other;

    if (lock != NONE) {
        link = find_hold(lo, thread, lock);
        if (*link != NONE) {
            release(lo, link);
            return;
        }
    }
    if (flags & LO_MINE)
        return; /* taken before the checker began, or not recorded */
    if (lock == NONE && !lo->lost)
        lock = get_lock(lo, address, flags);
    if (lock == NONE)
        return;
    other = holder(lo, lock);
    if (!lo->lost)
        report_lock(lo, LO_UNLOCK, at, lock, NULL, other);
    if (other != NULL && (flags & LO_FREES))
        release(lo, find_hold(lo, other->thread, lock));
}

void
__lock_order_destroy(struct lock_order *lo, const struct lo_place *at, uintptr_t address) {
    uint16_t lock = find_lock(lo, address);

    if (lock != NONE && lo->locks[lock].holds != 0)
        report_lock(lo, LO_DESTROY, at, lock, NULL, holder(lo, lock));
}

void
__lock_order_forget(struct lock_order *lo, uintptr_t address) {
    uint16_t lock = find_lock(lo, address), other, *p;
    struct lock *l;
    unsigned i;

    if (lock == NONE)
        return;
    l = &lo->locks[lock];
    for (i = 0; l->holds != 0 && i < lo->max.holds; i++)
        for (p = &lo->hold_hash[i]; *p != NONE;)
            if (lo->holds[*p].lock == lock)
                drop_hold(lo, p);
            else
                p = &lo->holds[*p].next;
    while (l->out != NONE) {
        other = lo->edges[l->out].to;
        drop_edge(lo, l->out);
        drop_lock(lo, other);
    }
    while (l->in != NONE) {
        other = lo->edges[l->in].from;
        drop_edge(lo, l->in);
        drop_lock(lo, other);
    }
    l->reported = 0;
    drop_lock(lo, lock);
}

void
__lock_order_thread_end(struct lock_order *lo, uintptr_t thread, int quiet) {
    uint16_t *p = holds_of(lo, thread), lock;

    while (*p != NONE) {
        struct hold *h = &lo->holds[*p];

        if (h->thread != thread) {
            p = &h->next;
            continue;
        }
        lock = h->lock;
        if (!quiet)
            report_lock(lo, LO_THREAD_END, &h->at, lock, h, NULL);
        drop_hold(lo, p);
        drop_lock(lo, lock);
    }
}

/* ---- the text ---- */

static void
print_stack(const struct lo_output *out, void *const *stack, unsigned depth) {
    char line[200], symbol[160];
    unsigned i;

    for (i = 0; i < depth; i++) {
        out->symbol(out->context, stack[i], symbol, sizeof(symbol));
        snprintf(line, sizeof(line), "      #%u %s\n", i, symbol);
        out->text(out->context, line);
    }
}

static const char *
lock_type(unsigned flags) {
    return flags & LO_RWLOCK ? "rwlock" : "mutex";
}

static const char *
lock_mode(unsigned flags) {
    return !(flags & LO_RWLOCK) ? "" : flags & LO_READ ? " (read)" : " (write)";
}

void
__lock_order_print(const struct lo_report *r, const struct lo_output *out) {
    static const char *const limit[] = {
        "too many locks, the further ones are not checked",
        "too many locks held at once, the further ones are not checked",
        "too many lock orders, the further ones are not checked",
        "a lock order is part of too many or too long chains, not all of them were checked",
        "too many reports, this was the last one",
    };
    static const char *const does[][2] = {
        { "waits for itself: it holds", " already" },
        { "unlocks", ", which it does not hold" },
        { "destroys", ", which is locked" },
        { "has ended and still holds", "" },
    };
    const struct lo_step *s = &r->step[0];
    char line[240];
    unsigned i;

    if (r->kind >= LO_FULL_LOCKS) {
        snprintf(line, sizeof(line), "[clib4] lock check: %s\n", limit[r->kind - LO_FULL_LOCKS]);
        out->text(out->context, line);
        return;
    }
    if (r->kind == LO_CYCLE) {
        snprintf(line, sizeof(line), "[clib4] lock check: possible deadlock, %u locks are taken in different orders\n", r->steps);
        out->text(out->context, line);
        for (i = 0; i < r->steps; i++, s++) {
            snprintf(line, sizeof(line), "  thread %u '%s' took %s 0x%08lx%s while it held %s 0x%08lx%s:\n", s->at.thread,
                     s->at.name, lock_type(s->to_flags), (unsigned long) s->to, lock_mode(s->to_flags),
                     lock_type(s->from_flags), (unsigned long) s->from, lock_mode(s->from_flags));
            out->text(out->context, line);
            print_stack(out, s->at.stack, s->at.depth);
            snprintf(line, sizeof(line), "    it had taken %s 0x%08lx here:\n", lock_type(s->from_flags), (unsigned long) s->from);
            out->text(out->context, line);
            print_stack(out, s->before, s->before_depth);
        }
        return;
    }
    snprintf(line, sizeof(line), "[clib4] lock check: thread %u '%s' %s %s 0x%08lx%s\n", s->at.thread, s->at.name,
             does[r->kind - LO_RELOCK][0], lock_type(s->to_flags), (unsigned long) s->to, does[r->kind - LO_RELOCK][1]);
    out->text(out->context, line);
    if (r->kind != LO_THREAD_END)
        print_stack(out, s->at.stack, s->at.depth);
    if (r->kind == LO_RELOCK || r->kind == LO_THREAD_END) {
        out->text(out->context, "    it had taken it here:\n");
        print_stack(out, s->before, s->before_depth);
    }
    if (r->steps == 2) {
        s++;
        snprintf(line, sizeof(line), "    thread %u '%s' holds it, taken here:\n", s->at.thread, s->at.name);
        out->text(out->context, line);
        print_stack(out, s->at.stack, s->at.depth);
    }
}
