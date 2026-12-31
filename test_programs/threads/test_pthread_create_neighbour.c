/*
 * A thread starts another one while the thread in the next slot is alive.
 * pthread_create() must not wait for that neighbour: with a wrong index into
 * __pthread_unparented_pids it stood still for 2 seconds, with thread_sem held.
 */
#include <pthread.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

#define MOST_MS 500

static volatile int stop;

static long
ms_since(const struct timespec *then) {
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return (long) (now.tv_sec - then->tv_sec) * 1000 + (now.tv_nsec - then->tv_nsec) / 1000000;
}

static void *
stays(void *arg) {
    while (!stop)
        usleep(20000);
    return arg;
}

static void *
ends(void *arg) {
    return arg;
}

/* Not the main thread: only the threads that another thread starts are looked after by their process id. */
static void *
starter(void *arg) {
    pthread_t first, neighbour, again;
    struct timespec before;
    long took, longest = 0;
    int i;

    if (pthread_create(&first, NULL, ends, NULL) != 0 ||      /* slot n */
        pthread_create(&neighbour, NULL, stays, NULL) != 0)   /* slot n + 1 */
        return "pthread_create() failed";
    pthread_join(first, NULL);                                /* slot n is free */

    for (i = 0; i < 3; i++) {
        clock_gettime(CLOCK_MONOTONIC, &before);
        if (pthread_create(&again, NULL, ends, NULL) != 0)    /* slot n again */
            return "pthread_create() failed";
        took = ms_since(&before);
        if (took > longest)
            longest = took;
        pthread_join(again, NULL);
    }
    stop = 1;
    pthread_join(neighbour, NULL);

    printf("longest pthread_create(): %ld ms\n", longest);
    return longest > MOST_MS ? "it waited for the neighbour" : arg;
}

int
main(void) {
    pthread_t thread;
    void *trouble = NULL;

    if (pthread_create(&thread, NULL, starter, NULL) != 0)
        trouble = "pthread_create() failed";
    else
        pthread_join(thread, &trouble);

    if (trouble != NULL) {
        printf("FAILED: %s\n", (const char *) trouble);
        return 5;
    }
    printf("OK\n");
    return 0;
}
