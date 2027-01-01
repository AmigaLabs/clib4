/*
 * The lock order checker's core (library/pthread/lock_order.c) against a slow
 * and simple model of it: random threads take, release, destroy and re-make
 * locks, and each report has to be the one the model expects.
 *
 * Runs on any system:
 *   cc lock_order_model.c && ./a.out [runs [first seed]]
 * and with libFuzzer:
 *   clang -DLOCK_ORDER_FUZZ -fsanitize=fuzzer,address,undefined lock_order_model.c
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../library/pthread/lock_order.c"

#define LOCKS   6
#define THREADS 4
#define EDGES   (LOCKS * LOCKS * 4)
#define KNOWN   4000

#define ADDRESS(lock) ((uintptr_t) 0x1000 + (uintptr_t) (lock) * 16)
#define THREAD(thread) ((uintptr_t) 0x80000 + (uintptr_t) (thread) * 256)
#define IS_RW(lock) ((lock) >= 3)

struct m_hold {
    int lock, read, count, where;
    unsigned order;
};

struct m_edge {
    int used, from, to, from_read, to_read, thread, where, before;
    int gate[LOCKS]; /* 0 no, 1 read, 2 write */
    unsigned gate_made[LOCKS];
};

static struct {
    struct m_hold hold[THREADS][LOCKS];
    int holds[THREADS];
    struct m_edge edge[EDGES];
    unsigned made[LOCKS]; /* how often there was a new lock here */
    unsigned said[LOCKS];
    int known_length[KNOWN];
    unsigned known_lock[KNOWN][LOCKS];
    int known;
    unsigned order, limits;
    int where;
    int exact; /* no table can become full */
} m;

static struct lock_order *lo;

#define CHECK(ok) do { if (!(ok)) fail(#ok, __LINE__); } while (0)
static void
fail(const char *what, int line) {
    printf("FAIL: line %d, step %d: %s\n", line, m.where, what);
    fflush(stdout);
    abort();
}

static void
no_text(void *context, const char *text) {
    size_t length = strlen(text);

    (void) context;
    CHECK(length > 1 && text[length - 1] == '\n');
}

static void
no_symbol(void *context, void *address, char *buffer, size_t size) {
    (void) context;
    snprintf(buffer, size, "%p", address);
}

/* The next report, without those that something is full */
static const struct lo_report *
next(void) {
    static const struct lo_output out = { no_text, no_symbol, NULL };
    const struct lo_report *r;

    while ((r = __lock_order_next(lo)) != NULL) {
        __lock_order_print(r, &out);
        if (r->kind < LO_FULL_LOCKS)
            break;
        CHECK(!m.exact);
        CHECK(!(m.limits & 1u << r->kind));
        m.limits |= 1u << r->kind;
    }
    return r;
}

static struct lo_place
place(int thread) {
    struct lo_place at;

    memset(&at, 0, sizeof(at));
    at.thread = (unsigned) thread;
    at.depth = 1;
    snprintf(at.name, sizeof(at.name), "t%d", thread);
    at.stack[0] = (void *) (uintptr_t) m.where;
    return at;
}

static int
find(int thread, int lock) {
    int i;

    for (i = 0; i < m.holds[thread]; i++)
        if (m.hold[thread][i].lock == lock)
            return i;
    return -1;
}

static void
unhold(int thread, int i) {
    m.holds[thread]--;
    memmove(&m.hold[thread][i], &m.hold[thread][i + 1], (size_t) (m.holds[thread] - i) * sizeof(struct m_hold));
}

/* The thread that has held the lock longest, or -1 */
static int
oldest(int lock) {
    int t, i, best = -1;
    unsigned order = 0;

    for (t = 0; t < THREADS; t++)
        if ((i = find(t, lock)) >= 0 && (best < 0 || m.hold[t][i].order < order)) {
            best = t;
            order = m.hold[t][i].order;
        }
    return best;
}

static struct m_edge *
edge(int from, int to, int from_read, int to_read) {
    return &m.edge[(from * LOCKS + to) * 4 + from_read * 2 + to_read];
}

/* A report about one lock */
static void
expect(enum lo_kind kind, int lock, int thread, int where, int before, int other) {
    const struct lo_report *r;

    if (!m.exact || (m.said[lock] & 1u << kind))
        return;
    m.said[lock] |= 1u << kind;
    r = next();
    CHECK(r != NULL);
    CHECK(r->kind == kind);
    CHECK(r->step[0].to == ADDRESS(lock));
    CHECK(!(r->step[0].to_flags & LO_RWLOCK) == !IS_RW(lock));
    CHECK(r->step[0].at.thread == (unsigned) thread);
    CHECK(r->step[0].at.stack[0] == (void *) (uintptr_t) where);
    CHECK(r->step[0].before_depth == (before != 0));
    CHECK(r->step[0].before[0] == (void *) (uintptr_t) before);
    CHECK(r->steps == (other < 0 ? 1 : 2));
    if (other >= 0) {
        CHECK(r->step[1].at.thread == (unsigned) other);
        CHECK(r->step[1].at.stack[0] == (void *) (uintptr_t) m.hold[other][find(other, lock)].where);
    }
}

static int
apart(const struct m_edge *a, const struct m_edge *b) {
    int i;

    for (i = 0; i < LOCKS; i++)
        if (a->gate[i] + b->gate[i] > 2 && a->gate[i] && b->gate[i] && a->gate_made[i] == b->gate_made[i])
            return 1;
    return 0;
}

static int
was_known(const int *lock, int n) {
    int k, turn, i;

    for (k = 0; k < m.known; k++)
        for (turn = 0; m.known_length[k] == n && turn < n; turn++) {
            for (i = 0; i < n && m.known_lock[k][(i + turn) % n] == m.made[lock[i]] * LOCKS + (unsigned) lock[i]; i++)
                ;
            if (i == n)
                return 1;
        }
    return 0;
}

/* Is there a way to choose the modes of the edges lock[0] -> lock[1] ... -> lock[0]? */
static int
choose(const int *lock, int n, int k, const struct m_edge **chosen) {
    int modes, i;

    if (k == n)
        return !(chosen[n - 1]->to_read && chosen[0]->from_read);
    for (modes = 0; modes < 4; modes++) {
        const struct m_edge *e = edge(lock[k], lock[(k + 1) % n], modes >> 1, modes & 1);

        if (!e->used || (chosen[k - 1]->to_read && e->from_read))
            continue;
        for (i = 0; i < k && !apart(chosen[i], e); i++)
            ;
        chosen[k] = e;
        if (i == k && choose(lock, n, k + 1, chosen))
            return 1;
    }
    return 0;
}

/* Any order of "length" different locks that begins with the edge's two */
static int
some_cycle(const struct m_edge *e, int *lock, int n, int length) {
    const struct m_edge *chosen[LOCKS];
    int i, k;

    if (n == length) {
        chosen[0] = e;
        return choose(lock, n, 1, chosen) && !was_known(lock, n);
    }
    for (i = 0; i < LOCKS; i++) {
        for (k = 0; k < n && lock[k] != i; k++)
            ;
        lock[n] = i;
        if (k == n && some_cycle(e, lock, n + 1, length))
            return 1;
    }
    return 0;
}

static void
check_cycle(const struct lo_report *r, const struct m_edge *changed) {
    const struct m_edge *e[LOCKS];
    int lock[LOCKS], i, k, n = (int) r->steps;

    CHECK(n >= 2 && n <= LOCKS && m.known < KNOWN);
    for (i = 0; i < n; i++) {
        const struct lo_step *s = &r->step[i], *after = &r->step[(i + 1) % n];

        lock[i] = (int) ((s->from - ADDRESS(0)) / 16);
        k = (int) ((s->to - ADDRESS(0)) / 16);
        CHECK(after->from == s->to);
        CHECK(!((after->from_flags & LO_READ) && (s->to_flags & LO_READ)));
        CHECK((s->from_flags & LO_RWLOCK) == (IS_RW(lock[i]) ? LO_RWLOCK : 0));
        CHECK((s->to_flags & LO_RWLOCK) == (IS_RW(k) ? LO_RWLOCK : 0));
        e[i] = edge(lock[i], k, s->from_flags & LO_READ, s->to_flags & LO_READ);
        CHECK(e[i]->used || (!m.exact && (IS_RW(k) || IS_RW(lock[i]))));
        if (!m.exact)
            continue;
        CHECK(s->at.thread == (unsigned) e[i]->thread);
        CHECK(s->at.stack[0] == (void *) (uintptr_t) e[i]->where);
        CHECK(s->before_depth == 1 && s->before[0] == (void *) (uintptr_t) e[i]->before);
    }
    for (i = 0; i < n; i++)
        for (k = 0; k < i; k++) {
            CHECK(lock[i] != lock[k]);
            CHECK(!m.exact || !apart(e[i], e[k]));
        }
    CHECK(!was_known(lock, n));
    CHECK(!m.exact || e[0] == changed);
    m.known_length[m.known] = n;
    for (i = 0; i < n; i++)
        m.known_lock[m.known][i] = m.made[lock[i]] * LOCKS + (unsigned) lock[i];
    m.known++;
}

/* With tables that are too small there can be fewer reports, but no wrong ones. */
static void
no_wrong_ones(int thread, int ends) {
    const struct lo_report *r;
    int lock;

    while (!m.exact && (r = next()) != NULL) {
        if (r->kind == LO_CYCLE) {
            check_cycle(r, NULL);
            continue;
        }
        lock = (int) ((r->step[0].to - ADDRESS(0)) / 16);
        CHECK(!(m.said[lock] & 1u << r->kind));
        m.said[lock] |= 1u << r->kind;
        CHECK(r->step[0].at.thread == (unsigned) thread);
        CHECK((r->kind == LO_THREAD_END) == ends);
        if (r->kind == LO_DESTROY)
            CHECK(oldest(lock) >= 0);
        else
            CHECK((find(thread, lock) >= 0) == (r->kind != LO_UNLOCK));
    }
}

static void
take(int thread, int lock, unsigned flags) {
    struct lo_place at = place(thread);
    const int read = (flags & LO_READ) != 0, i = find(thread, lock);
    int k, g, length;
    struct m_hold *h;

    if (i >= 0 && !IS_RW(lock))
        flags |= LO_MINE;
    __lock_order_taken(lo, THREAD(thread), &at, ADDRESS(lock), flags);
    if (i >= 0) {
        no_wrong_ones(thread, 0);
        h = &m.hold[thread][i];
        if (!(flags & LO_TRY) && ((flags & LO_HANGS) || (h->read && !read)))
            expect(LO_RELOCK, lock, thread, m.where, h->where, -1);
        h->count++;
        return;
    }
    for (k = 0; !(flags & LO_TRY) && k < m.holds[thread]; k++) {
        struct m_edge *e, new;
        int order[LOCKS];

        h = &m.hold[thread][k];
        e = edge(h->lock, lock, h->read, read);
        memset(&new, 0, sizeof(new));
        for (g = 0; g < m.holds[thread]; g++) {
            new.gate[m.hold[thread][g].lock] = m.hold[thread][g].read ? 1 : 2;
            new.gate_made[m.hold[thread][g].lock] = m.made[m.hold[thread][g].lock];
        }
        if (e->used) {
            for (g = 0; g < LOCKS; g++)
                if (e->gate[g] == 0 || e->gate_made[g] != new.gate_made[g])
                    new.gate[g] = 0;
                else if (e->gate[g] < new.gate[g])
                    new.gate[g] = e->gate[g];
            if (memcmp(new.gate, e->gate, sizeof(new.gate)) == 0)
                continue;
        }
        new.used = 1;
        new.from = h->lock;
        new.to = lock;
        new.from_read = h->read;
        new.to_read = read;
        new.thread = thread;
        new.where = m.where;
        new.before = h->where;
        *e = new;
        if (!m.exact)
            continue;
        order[0] = e->from;
        order[1] = e->to;
        for (length = 2; length <= LOCKS; length++)
            if (some_cycle(e, order, 2, length)) {
                const struct lo_report *r = next();

                CHECK(r != NULL && r->kind == LO_CYCLE);
                CHECK((int) r->steps == length);
                check_cycle(r, e);
                break;
            }
    }
    no_wrong_ones(thread, 0);
    h = &m.hold[thread][m.holds[thread]++];
    h->lock = lock;
    h->read = read;
    h->count = 1;
    h->where = m.where;
    h->order = ++m.order;
}

static void
give(int thread, int lock, unsigned flags) {
    struct lo_place at = place(thread);
    int i = find(thread, lock);

    __lock_order_released(lo, THREAD(thread), &at, ADDRESS(lock), flags);
    no_wrong_ones(thread, 0);
    if (i < 0) {
        if (flags & LO_MINE)
            return;
        i = oldest(lock);
        expect(LO_UNLOCK, lock, thread, m.where, 0, i);
        if (i < 0 || !(flags & LO_FREES))
            return;
        thread = i;
        i = find(thread, lock);
    }
    if (--m.hold[thread][i].count == 0)
        unhold(thread, i);
}

static void
forget(int lock) {
    int t, i;

    __lock_order_forget(lo, ADDRESS(lock));
    for (t = 0; t < THREADS; t++)
        if ((i = find(t, lock)) >= 0)
            unhold(t, i);
    for (i = 0; i < EDGES; i++)
        if (m.edge[i].from == lock || m.edge[i].to == lock)
            m.edge[i].used = 0;
    m.made[lock]++;
    m.said[lock] = 0;
}

static void
end(int thread, int quiet) {
    int i;

    __lock_order_thread_end(lo, THREAD(thread), quiet);
    no_wrong_ones(thread, 1);
    for (i = 0; i < m.holds[thread]; i++)
        if (!quiet)
            expect(LO_THREAD_END, m.hold[thread][i].lock, thread, m.hold[thread][i].where, m.hold[thread][i].where, -1);
    m.holds[thread] = 0;
}

static unsigned
count_free(void) {
    unsigned n = 0;
    uint16_t i;

    for (i = lo->free_lock; i != NONE; i = lo->locks[i].next)
        n++;
    for (i = lo->free_hold; i != NONE; i = lo->holds[i].next)
        n++;
    for (i = lo->free_edge; i != NONE; i = lo->edges[i].next)
        n++;
    return n;
}

/* Only locks that are held, have an order or were reported have an entry. */
static void
check_used(void) {
    int lock, used = LOCKS, i;

    for (i = lo->free_lock; i != NONE; i = lo->locks[i].next)
        used--;
    for (lock = 0; lock < LOCKS; lock++) {
        for (i = 0; i < EDGES && !(m.edge[i].used && (m.edge[i].from == lock || m.edge[i].to == lock)); i++)
            ;
        used -= i < EDGES || m.said[lock] || oldest(lock) >= 0;
    }
    CHECK(used == 0);
}

static void
run(const unsigned char *data, size_t size) {
    struct lo_limits max = { LOCKS, LOCKS * THREADS, EDGES, KNOWN, 1000000 };
    void *memory;
    size_t i;
    int t;

    if (size == 0)
        return;
    memset(&m, 0, sizeof(m));
    m.exact = data[0] < 200;
    if (!m.exact) {
        max.locks = 1u + data[0] % 6;
        max.holds = 1u + data[0] % 5;
        max.edges = 1u + data[0] % 11;
        max.reports = 1u + data[0] % 7;
        max.search = 1u + data[0] % 13;
    }
    memory = calloc(1, __lock_order_size(&max));
    lo = __lock_order_init(memory, &max);
    for (i = 1; i + 1 < size; i += 2) {
        const int thread = data[i] % THREADS, lock = data[i + 1] % LOCKS, what = data[i] / THREADS % 16;
        const unsigned more = data[i + 1] / LOCKS, rw = IS_RW(lock) ? LO_RWLOCK | (more & LO_READ) : 0;

        m.where++;
        if (what < 7)
            take(thread, lock, rw | (!rw && (more & 2) ? LO_HANGS : 0));
        else if (what == 7)
            take(thread, lock, rw | LO_TRY);
        else if (what < 13) {
            /* Mostly one that it holds */
            const int held = m.holds[thread] && more % 8 != 0 ? m.hold[thread][(int) more % m.holds[thread]].lock : lock;

            give(thread, held, (IS_RW(held) ? LO_RWLOCK : 0) | (more % 3 == 0 ? LO_FREES : more % 3 == 1 ? LO_MINE : 0));
        } else if (what == 13) {
            struct lo_place at = place(thread);

            __lock_order_destroy(lo, &at, ADDRESS(lock));
            no_wrong_ones(thread, 0);
            if (oldest(lock) >= 0)
                expect(LO_DESTROY, lock, thread, m.where, 0, oldest(lock));
        } else if (what == 14)
            forget(lock);
        else
            end(thread, (int) (more & 1));
        CHECK(next() == NULL);
        if (m.exact)
            check_used();
    }
    for (t = 0; t < THREADS; t++)
        end(t, 1);
    for (t = 0; t < LOCKS; t++)
        forget(t);
    CHECK(next() == NULL);
    CHECK(count_free() == max.locks + max.holds + max.edges);
    free(memory);
}

#ifdef LOCK_ORDER_FUZZ
int LLVMFuzzerTestOneInput(const unsigned char *data, size_t size);
int
LLVMFuzzerTestOneInput(const unsigned char *data, size_t size) {
    run(data, size);
    return 0;
}
#else
int
main(int argc, char **argv) {
    const unsigned long runs = argc > 1 ? strtoul(argv[1], NULL, 0) : 2000;
    unsigned long seed = argc > 2 ? strtoul(argv[2], NULL, 0) : 1, n;
    unsigned char data[1200];

    for (n = 0; n < runs; n++) {
        uint32_t x = (uint32_t) (seed + n) * 2654435761u | 1;
        size_t i, size = 20 + n % (sizeof(data) - 20);

        for (i = 0; i < size; i++) {
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            data[i] = (unsigned char) (x >> 11);
        }
        run(data, size);
    }
    printf("ok: %lu random runs agree with the model\n", runs);
    return 0;
}
#endif
