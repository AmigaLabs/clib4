/*
 * Three threads, then the main one, wait for a mutex with a time limit. Each
 * wait has to end when its time is over. With one timer for the whole program
 * its signal went to the main thread, and the others waited forever.
 */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static volatile int held;

static long
now_ms(void) {
    struct timespec now;

    clock_gettime(CLOCK_REALTIME, &now);
    return (long) (now.tv_sec % 100000) * 1000 + now.tv_nsec / 1000000;
}

static void *
waits(void *arg) {
    struct timespec until;
    long start = now_ms(), took;
    int result;

    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_nsec += 100000000L;
    if (until.tv_nsec >= 1000000000L) {
        until.tv_sec++;
        until.tv_nsec -= 1000000000L;
    }
    result = pthread_mutex_timedlock(&mutex, &until);
    took = now_ms() - start;
    printf("result %d after %ld ms\n", result, took);
    if (result != ETIMEDOUT)
        return "no ETIMEDOUT";
    return took < 90 || took > 1000 ? "not after 100 ms" : arg;
}

static void *
holds(void *arg) {
    pthread_mutex_lock(&mutex);
    held = 1;
    while (held == 1)
        usleep(10000);
    pthread_mutex_unlock(&mutex);
    return arg;
}

int
main(void) {
    pthread_t threads[3];
    void *trouble = NULL, *each;
    int i;

    pthread_mutex_lock(&mutex);
    for (i = 0; i < 3; i++)
        pthread_create(&threads[i], NULL, waits, NULL);
    for (i = 0; i < 3; i++) {
        pthread_join(threads[i], &each);
        if (each != NULL)
            trouble = each;
    }
    pthread_mutex_unlock(&mutex);

    pthread_create(&threads[0], NULL, holds, NULL);
    while (held == 0)
        usleep(10000);
    each = waits(NULL);
    if (each != NULL)
        trouble = each;
    held = 2;
    pthread_join(threads[0], NULL);

    if (trouble != NULL) {
        printf("FAILED: %s\n", (const char *) trouble);
        return 5;
    }
    printf("OK\n");
    return 0;
}
