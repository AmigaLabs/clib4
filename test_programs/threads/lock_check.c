/*
 * The lock order checker of libpthread, CLIB4_LOCK_CHECK (library/pthread/README.md):
 * each thing it reports, and each that has to stay silent. Run it
 *   - without the variable: no case may report anything;
 *   - with 1: each case gives its reports, no more and no fewer;
 *   - with 2: the first report calls abort().
 * The reports are caught with a file in place of stderr. In one case a thread
 * waits for itself until the program ends, which takes two seconds. With an argument
 * it is the program of another case.
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define CATCH "T:lock_check.txt"
#define CATCH_END "T:lock_check_end.txt"
#define HEAD "[clib4] lock check: "

static pthread_mutex_t a = PTHREAD_MUTEX_INITIALIZER, b = PTHREAD_MUTEX_INITIALIZER, c = PTHREAD_MUTEX_INITIALIZER;
static pthread_rwlock_t r, s;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static char text[65536];
static const char *file = CATCH;
static int mode, failed, saved_stderr, go;

static void
check(int good, const char *what) {
    printf("%s: %s\n", good ? "ok" : "FAIL", what);
    if (!good)
        failed++;
    fflush(stdout);
}

static void
catch_stderr(void) {
    int fd;

    fd = open(file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd != STDERR_FILENO) {
        dup2(fd, STDERR_FILENO);
        close(fd);
    }
}

/* How many reports the case made, and do they have both texts? */
static void
expect(int reports, const char *one, const char *two, const char *what) {
    char *at;
    int fd, n = 0;
    ssize_t length;

    dup2(saved_stderr, STDERR_FILENO);
    fd = open(file, O_RDONLY);
    length = read(fd, text, sizeof(text) - 1);
    close(fd);
    text[length > 0 ? length : 0] = '\0';
    file = CATCH;
    for (at = text; (at = strstr(at, HEAD)) != NULL; at++)
        n++;
    if (mode == 0)
        reports = 0;
    check(n == reports && (reports == 0 || (strstr(text, one) != NULL && strstr(text, two) != NULL)), what);
    if (n != reports || (reports != 0 && (!strstr(text, one) || !strstr(text, two))))
        printf("expected %d, got %d:\n%s", reports, n, text);
    catch_stderr();
}

static void
run(void *(*start)(void *), void *arg) {
    pthread_t t;

    pthread_create(&t, NULL, start, arg);
    pthread_join(t, NULL);
}

/* Each case begins with locks that nobody has seen. */
static void
fresh(void) {
    pthread_mutex_init(&a, NULL);
    pthread_mutex_init(&b, NULL);
    pthread_mutex_init(&c, NULL);
    pthread_rwlock_init(&r, NULL);
    pthread_rwlock_init(&s, NULL);
}

static void
deadline(struct timespec *at, int seconds) {
    clock_gettime(CLOCK_REALTIME, at);
    at->tv_sec += seconds;
}

/* ---- orders ---- */

static void *
a_then_b(void *arg) {
    pthread_setname_np(pthread_self(), "first");
    pthread_mutex_lock(&a);
    pthread_mutex_lock(&b);
    pthread_mutex_unlock(&b);
    pthread_mutex_unlock(&a);
    return arg;
}

static void *
b_then_a(void *arg) {
    pthread_setname_np(pthread_self(), "second");
    pthread_mutex_lock(&b);
    pthread_mutex_lock(&a);
    pthread_mutex_unlock(&a);
    pthread_mutex_unlock(&b);
    return arg;
}

static void *
b_then_c(void *arg) {
    pthread_mutex_lock(&b);
    pthread_mutex_lock(&c);
    pthread_mutex_unlock(&c);
    pthread_mutex_unlock(&b);
    return arg;
}

static void *
c_then_a(void *arg) {
    pthread_mutex_lock(&c);
    pthread_mutex_lock(&a);
    pthread_mutex_unlock(&a);
    pthread_mutex_unlock(&c);
    return arg;
}

static void *
b_then_try_a(void *arg) {
    struct timespec at;

    pthread_mutex_lock(&b);
    if (pthread_mutex_trylock(&a) == 0)
        pthread_mutex_unlock(&a);
    deadline(&at, 1);
    if (pthread_mutex_timedlock(&a, &at) == 0)
        pthread_mutex_unlock(&a);
    pthread_mutex_unlock(&b);
    return arg;
}

static void *
try_b_then_a(void *arg) {
    pthread_mutex_trylock(&b);
    pthread_mutex_lock(&a);
    pthread_mutex_unlock(&a);
    pthread_mutex_unlock(&b);
    return arg;
}

static void *
hold_b(void *arg) {
    pthread_mutex_lock(&b);
    *(volatile int *) arg = 1;
    usleep(300000);
    pthread_mutex_unlock(&b);
    return arg;
}

/* Waits in timedlock, with c held, until it gets b, then takes a */
static void *
timed_b_then_a(void *arg) {
    struct timespec at;
    volatile int held = 0;
    pthread_t t;

    pthread_create(&t, NULL, hold_b, (void *) &held);
    while (!held)
        usleep(1000);
    deadline(&at, 5);
    pthread_mutex_lock(&c);
    if (pthread_mutex_timedlock(&b, &at) == 0) {
        pthread_mutex_lock(&a);
        pthread_mutex_unlock(&a);
        pthread_mutex_unlock(&b);
    }
    pthread_mutex_unlock(&c);
    pthread_join(t, NULL);
    return arg;
}

static void *
gated(void *arg) {
    pthread_mutex_lock(&c);
    ((void *(*)(void *)) arg)(NULL);
    pthread_mutex_unlock(&c);
    return NULL;
}

static void
orders(void) {
    fresh();
    run(a_then_b, NULL);
    run(a_then_b, NULL);
    expect(0, "", "", "always the same order");
    run(b_then_a, NULL);
    expect(1, "thread 2 'first' took mutex", "thread 2 'second' took mutex", "the other order, with both threads");
    if (mode != 0)
        check(strstr(text, "a_then_b+") != NULL && strstr(text, "b_then_a+") != NULL, "both stacks name the functions");
    if (mode != 0)
        check(strstr(text, "lock_check_") == NULL && strstr(text, "pthread_mutex_lock") == NULL, "and begin with the caller");
    run(b_then_a, NULL);
    run(a_then_b, NULL);
    expect(0, "", "", "the same two are reported once");

    pthread_mutex_destroy(&a);
    pthread_mutex_destroy(&b);
    pthread_mutex_init(&a, NULL);
    pthread_mutex_init(&b, NULL);
    run(b_then_a, NULL);
    expect(0, "", "", "new locks at the same addresses start fresh");

    memset(&a, 0, sizeof(a)); /* as a new static or C++ mutex in the same memory */
    memset(&b, 0, sizeof(b));
    run(a_then_b, NULL);
    expect(0, "", "", "also those set up by their initializer");

    fresh();
    run(a_then_b, NULL);
    run(b_then_c, NULL);
    expect(0, "", "", "a chain of three");
    run(c_then_a, NULL);
    expect(1, "possible deadlock, 3 locks", "it had taken", "a cycle of three");

    fresh();
    run(a_then_b, NULL);
    run(b_then_try_a, NULL);
    expect(0, "", "", "trylock and timedlock in the other order");
    run(try_b_then_a, NULL);
    expect(1, "possible deadlock, 2 locks", "try_b_then_a+", "a lock after a trylock in the other order");

    fresh();
    run(a_then_b, NULL);
    run(b_then_c, NULL); /* against the order of the timedlock, which has none */
    run(timed_b_then_a, NULL);
    expect(1, "possible deadlock, 2 locks", "timed_b_then_a+", "a lock after a timedlock that waited");

    fresh();
    run(gated, a_then_b);
    run(gated, b_then_a);
    expect(0, "", "", "both orders under a third lock");
    run(a_then_b, NULL);
    expect(1, "possible deadlock, 2 locks", "", "and once without it");
}

/* ---- read-write locks ---- */

static void *
read_r_s(void *arg) {
    pthread_rwlock_rdlock(&r);
    pthread_rwlock_rdlock(&s);
    pthread_rwlock_unlock(&s);
    pthread_rwlock_unlock(&r);
    return arg;
}

static void *
read_s_r(void *arg) {
    pthread_rwlock_rdlock(&s);
    pthread_rwlock_rdlock(&r);
    pthread_rwlock_unlock(&r);
    pthread_rwlock_unlock(&s);
    return arg;
}

static void *
read_r_write_s(void *arg) {
    pthread_rwlock_rdlock(&r);
    pthread_rwlock_wrlock(&s);
    pthread_rwlock_unlock(&s);
    pthread_rwlock_unlock(&r);
    return arg;
}

static void *
write_r_s(void *arg) {
    pthread_rwlock_wrlock(&r);
    pthread_rwlock_wrlock(&s);
    pthread_rwlock_unlock(&s);
    pthread_rwlock_unlock(&r);
    return arg;
}

static void *
hold_s(void *arg) {
    pthread_rwlock_wrlock(&s);
    *(volatile int *) arg = 1;
    usleep(300000);
    pthread_rwlock_unlock(&s);
    return arg;
}

/* A lock that trywrlock and timedwrlock (with a wait) got is held: a is taken under it. */
static void *
try_r_then_a(void *arg) {
    if (pthread_rwlock_trywrlock(&r) == 0) {
        pthread_mutex_lock(&a);
        pthread_mutex_unlock(&a);
        pthread_rwlock_unlock(&r);
    }
    return arg;
}

static void *
timed_s_then_a(void *arg) {
    struct timespec at;
    volatile int held = 0;
    pthread_t t;

    deadline(&at, 5);
    pthread_create(&t, NULL, hold_s, (void *) &held);
    while (!held)
        usleep(1000);
    if (pthread_rwlock_timedwrlock(&s, &at) == 0) {
        pthread_mutex_lock(&a);
        pthread_mutex_unlock(&a);
        pthread_rwlock_unlock(&s);
    }
    pthread_join(t, NULL);
    return arg;
}

static void *
a_then_r_s(void *arg) {
    pthread_mutex_lock(&a);
    pthread_rwlock_rdlock(&r);
    pthread_rwlock_unlock(&r);
    pthread_rwlock_rdlock(&s);
    pthread_rwlock_unlock(&s);
    pthread_mutex_unlock(&a);
    return arg;
}

static void *
s_then_c(void *arg) {
    pthread_rwlock_wrlock(&s);
    pthread_mutex_lock(&c);
    pthread_mutex_unlock(&c);
    pthread_rwlock_unlock(&s);
    return arg;
}

/* All the ways to take one that do not make an order */
static void *
try_s_r(void *arg) {
    struct timespec at;
    volatile int held = 0;
    pthread_t t;

    deadline(&at, 5);
    pthread_rwlock_rdlock(&s);
    if (pthread_rwlock_tryrdlock(&r) == 0)
        pthread_rwlock_unlock(&r);
    if (pthread_rwlock_trywrlock(&r) == 0)
        pthread_rwlock_unlock(&r);
    if (pthread_rwlock_timedrdlock(&r, &at) == 0)
        pthread_rwlock_unlock(&r);
    if (pthread_rwlock_timedwrlock(&r, &at) == 0)
        pthread_rwlock_unlock(&r);
    pthread_rwlock_unlock(&s);
    /* With a wait, and against the order of s_then_c() */
    pthread_mutex_lock(&c);
    pthread_create(&t, NULL, hold_s, (void *) &held);
    while (!held)
        usleep(1000);
    if (pthread_rwlock_timedrdlock(&s, &at) == 0)
        pthread_rwlock_unlock(&s);
    pthread_join(t, NULL);
    held = 0;
    pthread_create(&t, NULL, hold_s, (void *) &held);
    while (!held)
        usleep(1000);
    if (pthread_rwlock_timedwrlock(&s, &at) == 0)
        pthread_rwlock_unlock(&s);
    pthread_join(t, NULL);
    pthread_mutex_unlock(&c);
    return arg;
}

static void *
read_twice(void *arg) {
    pthread_rwlock_rdlock(&r);
    pthread_rwlock_rdlock(&r);
    pthread_rwlock_unlock(&r);
    pthread_rwlock_unlock(&r);
    pthread_rwlock_wrlock(&r);
    pthread_rwlock_wrlock(&r); /* EDEADLK */
    pthread_rwlock_rdlock(&r);
    pthread_rwlock_unlock(&r);
    pthread_rwlock_unlock(&r);
    return arg;
}

static void *
unlock_r(void *arg) {
    *(int *) arg = pthread_rwlock_unlock(&r);
    return arg;
}

static void
read_write_locks(void) {
    pthread_rwlock_t two[2];
    int error = -1, i;

    fresh();
    run(read_r_s, NULL);
    run(read_s_r, NULL);
    run(read_twice, NULL);
    expect(0, "", "", "readers in both orders, and nested locks of one thread");
    run(read_r_write_s, NULL);
    expect(0, "", "", "a writer that waits for a reader, who waits for nobody");
    run(write_r_s, NULL);
    expect(1, "(write) while it held rwlock", "(read) while it held rwlock", "writers of both against the readers");

    fresh();
    run(write_r_s, NULL);
    run(s_then_c, NULL);
    run(try_s_r, NULL);
    expect(0, "", "", "try and timed locks in the other order");
    for (i = 0; i < 2; i++) { /* each time in the other order */
        pthread_rwlock_init(&two[0], NULL);
        pthread_rwlock_init(&two[1], NULL);
        pthread_rwlock_wrlock(&two[i]);
        pthread_rwlock_wrlock(&two[1 - i]);
        pthread_rwlock_unlock(&two[1 - i]);
        pthread_rwlock_unlock(&two[i]);
    }
    expect(0, "", "", "new read-write locks start fresh");

    fresh();
    run(a_then_r_s, NULL);
    run(try_r_then_a, NULL);
    expect(1, "try_r_then_a+", "", "a lock after a trywrlock");
    run(timed_s_then_a, NULL);
    expect(1, "timed_s_then_a+", "", "a lock after a timedwrlock that waited");

    fresh();
    run(unlock_r, &error);
    check(error == EPERM, "unlock of a free read-write lock gives EPERM");
    expect(1, "unlocks rwlock", "unlock_r+", "and is reported");
    fresh();
    pthread_rwlock_rdlock(&r);
    expect(0, "", "", "a read lock");
    pthread_rwlock_destroy(&r);
    expect(1, "destroys rwlock", "which is locked", "destroy of a read-write lock that is read");
}

/* ---- one lock ---- */

/* Another thread unlocks it meanwhile. */
static void *
lose_a(void *arg) {
    pthread_mutex_lock(&a);
    __sync_fetch_and_add(&go, 1);
    while (__sync_fetch_and_add(&go, 0) != 2)
        usleep(1000);
    return arg;
}

static void *
unlock_a(void *arg) {
    *(int *) arg = pthread_mutex_unlock(&a);
    return arg;
}

static void *
end_with_a(void *arg) {
    pthread_mutex_lock(&a);
    return arg;
}

static void *
exit_with_a(void *arg) {
    pthread_mutex_lock(&a);
    pthread_exit(arg);
    return arg;
}

static void
unlock_cleanup(void *arg) {
    pthread_mutex_unlock(arg);
}

static void *
wait_for_ever(void *arg) {
    pthread_mutex_lock(&a);
    pthread_cleanup_push(unlock_cleanup, &a);
    __sync_fetch_and_add(&go, 1);
    for (;;)
        pthread_cond_wait(&cond, &a);
    pthread_cleanup_pop(1);
    return arg;
}

/* Waits with a, which is given back and taken again while it holds b */
static void *
wait_with_b(void *arg) {
    struct timespec at;

    pthread_mutex_lock(&a);
    pthread_mutex_lock(&b);
    deadline(&at, 0);
    at.tv_nsec = at.tv_nsec < 900000000 ? at.tv_nsec + 100000000 : 999999999;
    pthread_cond_timedwait(&cond, &a, &at);
    pthread_mutex_unlock(&b);
    pthread_mutex_unlock(&a);
    return arg;
}

static void *
wait_under_b(void *arg) {
    pthread_mutex_lock(&b);
    pthread_mutex_lock(&a);
    __sync_fetch_and_add(&go, 1);
    pthread_cond_wait(&cond, &a);
    pthread_mutex_unlock(&a);
    pthread_mutex_unlock(&b);
    return arg;
}

static void
single_locks(void) {
    pthread_mutexattr_t attr;
    pthread_mutex_t kind;
    pthread_t t;
    int error = -1;

    fresh();
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&kind, &attr);
    pthread_mutex_lock(&kind);
    pthread_mutex_lock(&a);
    pthread_mutex_lock(&kind);
    pthread_mutex_trylock(&kind);
    pthread_mutex_unlock(&kind);
    pthread_mutex_unlock(&kind);
    pthread_mutex_unlock(&a);
    pthread_mutex_unlock(&kind);
    pthread_mutex_destroy(&kind);
    expect(0, "", "", "a recursive mutex locked again, over another one");
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_ERRORCHECK);
    pthread_mutex_init(&kind, &attr);
    pthread_mutex_lock(&kind);
    check(pthread_mutex_lock(&kind) == EDEADLK && pthread_mutex_trylock(&kind) == EBUSY, "an error checking mutex says it itself");
    pthread_mutex_unlock(&kind);
    expect(0, "", "", "so that is not reported");
    check(pthread_mutex_unlock(&kind) == EPERM, "its unlock by another thread, or of a free one, gives EPERM");
    expect(1, "unlocks mutex", "which it does not hold", "and is reported");
    pthread_mutex_destroy(&kind);

    pthread_mutex_lock(&a);
    run(unlock_a, &error);
    expect(1, "which it does not hold", "holds it, taken here", "unlock of another thread's mutex");
    check(error == 0, "which the unlock itself does not say");
    /* Nobody has it now: one more unlock would crash in exec's MutexRelease(). */

    fresh();
    go = 0;
    pthread_create(&t, NULL, lose_a, NULL);
    while (__sync_fetch_and_add(&go, 0) == 0)
        usleep(1000);
    pthread_mutex_unlock(&a);
    __sync_fetch_and_add(&go, 1);
    pthread_join(t, NULL);
    expect(1, "which it does not hold", "lose_a+", "after that the other thread does not end with it");

    fresh();
    pthread_mutex_lock(&a);
    check(pthread_mutex_destroy(&a) == EBUSY, "destroy of a locked mutex gives EBUSY");
    expect(1, "destroys mutex", "which is locked", "and is reported");
    pthread_mutex_unlock(&a);
    expect(0, "", "", "it is still the same mutex after that");

    fresh();
    run(end_with_a, NULL);
    expect(1, "has ended and still holds mutex", "end_with_a+", "a thread that returns with a lock");
    fresh();
    run(exit_with_a, NULL);
    expect(1, "has ended and still holds mutex", "exit_with_a+", "a thread that calls pthread_exit() with a lock");

    fresh();
    go = 0;
    pthread_create(&t, NULL, wait_for_ever, NULL);
    while (__sync_fetch_and_add(&go, 0) == 0)
        usleep(1000);
    usleep(100000);
    pthread_cancel(t);
    pthread_join(t, NULL);
    expect(0, "", "", "a cancelled condition wait, with a cleanup handler");

    fresh();
    go = 0;
    pthread_create(&t, NULL, wait_under_b, NULL);
    while (__sync_fetch_and_add(&go, 0) == 0)
        usleep(1000);
    usleep(100000);
    pthread_mutex_lock(&a);
    pthread_cond_signal(&cond);
    pthread_mutex_unlock(&a);
    pthread_join(t, NULL);
    expect(0, "", "", "a condition wait with an outer lock held");
    fresh();
    run(wait_with_b, NULL);
    expect(1, "possible deadlock, 2 locks", "pthread_cond_timedwait+", "one that takes its mutex again under an inner lock");
    fresh();
    close(STDERR_FILENO); /* so that writing the report fails */
    errno = 77;
    pthread_rwlock_unlock(&r);
    check(errno == 77, "a report leaves errno alone");
    catch_stderr();
    pthread_mutexattr_destroy(&attr);
}

/* ---- many threads at once ---- */

static pthread_mutex_t many[8];

static void *
busy(void *arg) {
    unsigned n = (unsigned) (size_t) arg, i;

    for (i = 0; i < 400; i++) {
        pthread_mutex_t own = PTHREAD_MUTEX_INITIALIZER;
        const unsigned x = (n * 7 + i * 13) % 7, y = x + 1 + (i + n) % (7 - x);

        pthread_mutex_lock(&many[x]);
        pthread_mutex_lock(&own);
        pthread_mutex_lock(&many[y]);
        pthread_mutex_unlock(&many[x]);
        pthread_mutex_unlock(&many[y]);
        pthread_mutex_unlock(&own);
        pthread_mutex_destroy(&own);
    }
    return NULL;
}

/* Reports from all threads at once, each in one piece */
static void *
many_reports(void *arg) {
    pthread_rwlock_t lock;
    int i;

    for (i = 0; i < 2; i++) {
        pthread_rwlock_init(&lock, NULL);
        pthread_rwlock_unlock(&lock);
        pthread_rwlock_destroy(&lock);
    }
    return arg;
}

static void
many_locks(void) {
    static pthread_mutex_t one[2500], two[2500];
    static pthread_rwlock_t three[4200];
    int i;

    for (i = 0; i < 2500; i++) {
        pthread_mutex_init(&one[i], NULL);
        pthread_mutex_init(&two[i], NULL);
        pthread_mutex_lock(&one[i]);
        pthread_mutex_lock(&two[i]);
        pthread_mutex_unlock(&two[i]);
        pthread_mutex_unlock(&one[i]);
        pthread_mutex_destroy(&one[i]);
        pthread_mutex_destroy(&two[i]);
    }
    for (i = 0; i < 4200; i++) {
        pthread_rwlock_init(&three[i], NULL);
        pthread_rwlock_wrlock(&three[i]);
        pthread_mutex_lock(&a);
        pthread_mutex_unlock(&a);
        pthread_rwlock_unlock(&three[i]);
        pthread_rwlock_destroy(&three[i]);
    }
    expect(0, "", "", "thousands of locks, destroyed after use, fill no table");
}

static void
many_threads(void) {
    pthread_t t[8];
    size_t i;

    for (i = 0; i < 8; i++)
        pthread_mutex_init(&many[i], NULL);
    for (i = 0; i < 8; i++)
        pthread_create(&t[i], NULL, busy, (void *) i);
    for (i = 0; i < 8; i++)
        pthread_join(t[i], NULL);
    expect(0, "", "", "eight threads that keep an order");
    for (i = 0; i < 8; i++)
        pthread_create(&t[i], NULL, many_reports, NULL);
    for (i = 0; i < 8; i++)
        pthread_join(t[i], NULL);
    expect(16, "many_reports+", "", "eight threads that report at once");
}

/* More locks at once than are recorded: said once, and nothing wrong follows. */
static void
too_many_locks(void) {
    static pthread_mutex_t full[2100];
    pthread_mutexattr_t attr;
    pthread_mutex_t nested;
    int i;

    fresh();
    for (i = 0; i < 2100; i++)
        pthread_mutex_init(&full[i], NULL);
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&nested, &attr);
    for (i = 0; i < 2100; i++)
        pthread_mutex_trylock(&full[i]);
    pthread_mutex_lock(&nested); /* not recorded any more */
    for (i = 0; i < 2100; i++)
        pthread_mutex_unlock(&full[i]);
    pthread_mutex_lock(&a);
    pthread_mutex_lock(&nested); /* so this is no order */
    pthread_mutex_unlock(&nested);
    pthread_mutex_unlock(&a);
    pthread_mutex_unlock(&nested);
    pthread_mutex_lock(&nested);
    pthread_mutex_lock(&a);
    pthread_mutex_unlock(&a);
    pthread_mutex_unlock(&nested);
    pthread_mutex_destroy(&nested);
    expect(1, "too many locks held at once", "", "more locks at once than are recorded");
}

/* ---- the end ---- */

static void *
lock_again(void *arg) {
    pthread_mutex_lock(&c);
    pthread_mutex_lock(&c);
    return arg;
}

/* Still there with a lock when the program ends: not reported */
static void *
sleep_with_lock(void *arg) {
    pthread_mutex_lock(&b);
    sleep(100);
    return arg;
}

static void
aborted(int sig) {
    static const char good[] = "ok: abort() at the first report\n";

    (void) sig;
    write(STDOUT_FILENO, good, sizeof(good) - 1);
    _exit(0);
}

/* The reports of this program as its exit() ends a thread that holds a lock */
static int
end_with_thread(void) {
    pthread_t t;

    file = CATCH_END;
    catch_stderr();
    fresh();
    pthread_create(&t, NULL, sleep_with_lock, NULL);
    usleep(100000);
    return 0;
}

int
main(int argc, char **argv) {
    const char *value = getenv("CLIB4_LOCK_CHECK");
    char command[300];
    pthread_t t;

    if (argc > 1)
        return end_with_thread();

    mode = value != NULL ? atoi(value) : 0;
    printf("CLIB4_LOCK_CHECK is %d\n", mode);
    if (mode == 2) {
        signal(SIGABRT, aborted);
        fresh();
        run(a_then_b, NULL);
        printf("ok: no report yet\n");
        fflush(stdout);
        pthread_mutex_lock(&b);
        pthread_mutex_lock(&a);
        printf("FAIL: it did not abort\n");
        return 1;
    }
    saved_stderr = dup(STDERR_FILENO);
    catch_stderr();
    orders();
    read_write_locks();
    single_locks();
    many_locks();
    many_threads();
    too_many_locks();
    snprintf(command, sizeof(command), "%s end", argv[0]);
    check(system(command) == 0, "a program that ends while a thread has a lock");
    file = CATCH_END;
    check(access(file, F_OK) == 0, "it has caught its reports");
    expect(0, "", "", "which is no error");
    fresh();
    if (mode != 0) {
        pthread_create(&t, NULL, lock_again, NULL);
        usleep(500000);
        expect(1, "waits for itself: it holds mutex", "lock_again+", "a thread that locks its mutex again, before it hangs");
    }
    dup2(saved_stderr, STDERR_FILENO);
    unlink(CATCH);
    unlink(CATCH_END);
    printf("%d failed\n", failed);
    return failed != 0;
}
