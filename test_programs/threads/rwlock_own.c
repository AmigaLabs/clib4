/*
 * A read-write lock and the thread that holds it for writing (issue #578):
 * trywrlock gives EBUSY, wrlock and timedwrlock EDEADLK, and one unlock is
 * enough to let another thread in.
 */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <time.h>

static pthread_rwlock_t lock = PTHREAD_RWLOCK_INITIALIZER;
static int bad;

static void
check(const char *what, int got, int want) {
    printf("%s: %s (%d, expected %d)\n", got == want ? "PASS" : "FAIL", what, got, want);
    if (got != want)
        bad = 1;
}

static void *
other(void *arg) {
    int r = pthread_rwlock_trywrlock(&lock);

    if (r == 0)
        pthread_rwlock_unlock(&lock);
    *(int *) arg = r;
    return NULL;
}

static int
other_thread(void) {
    pthread_t t;
    int r = -1;

    if (pthread_create(&t, NULL, other, &r) != 0)
        return -1;
    pthread_join(t, NULL);
    return r;
}

int main(void) {
    struct timespec at;

    clock_gettime(CLOCK_REALTIME, &at);
    at.tv_sec += 1;

    check("trywrlock, free", pthread_rwlock_trywrlock(&lock), 0);
    check("trywrlock, held by this thread", pthread_rwlock_trywrlock(&lock), EBUSY);
    check("wrlock, held by this thread", pthread_rwlock_wrlock(&lock), EDEADLK);
    check("timedwrlock, held by this thread", pthread_rwlock_timedwrlock(&lock, &at), EDEADLK);
    check("trywrlock, another thread", other_thread(), EBUSY);
    check("unlock", pthread_rwlock_unlock(&lock), 0);
    check("trywrlock, another thread after one unlock", other_thread(), 0);
    check("rdlock", pthread_rwlock_rdlock(&lock), 0);
    check("trywrlock with a reader, another thread", other_thread(), EBUSY);
    check("unlock", pthread_rwlock_unlock(&lock), 0);
    check("timedwrlock, free", pthread_rwlock_timedwrlock(&lock, &at), 0);
    check("unlock", pthread_rwlock_unlock(&lock), 0);
    printf("%s\n", bad ? "FAIL" : "PASS");
    return bad ? 10 : 0;
}
