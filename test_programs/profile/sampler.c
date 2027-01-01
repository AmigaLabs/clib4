/*
 * The sampling profiler of clib4.library, CLIB4_PROFILE=<file>. Runs itself under it and looks at what it wrote. Needs T:
 * and a Shell, and its own symbols: do not strip it, build it with -fno-optimize-sibling-calls.
 */
#define __USE_INLINE__
#include <proto/dos.h>
#include <dos/dostags.h>

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define PROFILE "T:sampler.folded"

static double
cpu(clockid_t which) {
    struct timespec t;

    clock_gettime(which, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static volatile unsigned sink;

/* A leaf, as most places where the time goes */
static __attribute__((noinline)) void leaf(void) { unsigned i; for (i = 0; i < 20000; i++) sink = sink * 5 + i; }
static __attribute__((noinline)) void spin_a(double s) { double e = cpu(CLOCK_THREAD_CPUTIME_ID) + s; while (cpu(CLOCK_THREAD_CPUTIME_ID) < e) leaf(); sink++; }
static __attribute__((noinline)) void spin_b(double s) { double e = cpu(CLOCK_THREAD_CPUTIME_ID) + s; while (cpu(CLOCK_THREAD_CPUTIME_ID) < e) leaf(); sink++; }
static __attribute__((noinline)) void sleeps(void) { usleep(500000); sink++; }
static __attribute__((noinline)) void deep(int n) { if (n > 0) deep(n - 1); else spin_b(0.3); sink++; }
static void *thread(void *s) { spin_a(*(double *) s); sink++; return NULL; }

static int
child(const char *what) {
    static double third = 0.3, more = 0.6;
    pthread_t t[2];
    int i;

    if (!strcmp(what, "split")) {
        spin_a(0.9);
        spin_b(0.3);
        sleeps();
    } else if (!strcmp(what, "threads")) {
        pthread_create(&t[0], NULL, thread, &third);
        pthread_create(&t[1], NULL, thread, &more);
        spin_b(0.3);
        pthread_join(t[0], NULL);
        pthread_join(t[1], NULL);
    } else if (!strcmp(what, "deep"))
        deep(100);
    else if (!strcmp(what, "many"))
        for (i = 0; i < 300; i++) {
            pthread_create(&t[0], NULL, thread, (double[]) {0.001});
            pthread_join(t[0], NULL);
        }
    printf("%.0f\n", cpu(CLOCK_PROCESS_CPUTIME_ID) * 1e6);
    return 0;
}

static int failed;
static char text[1 << 18];
static double used; /* by the child, as it says itself */

static void
check(int good, const char *what) {
    printf("%s: %s\n", good ? "PASS" : "FAIL", what);
    failed |= !good;
}

static void
run(const char *self, const char *what, const char *rate) {
    char line[300];
    FILE *f;
    size_t n;

    remove(PROFILE);
    SetVar("CLIB4_PROFILE", PROFILE, -1, GVF_GLOBAL_ONLY);
    SetVar("CLIB4_PROFILE_RATE", rate, -1, GVF_GLOBAL_ONLY);
    snprintf(line, sizeof(line), "%s >T:sampler.out %s", self, what);
    n = SystemTags(line, TAG_DONE);
    DeleteVar("CLIB4_PROFILE", GVF_GLOBAL_ONLY);
    DeleteVar("CLIB4_PROFILE_RATE", GVF_GLOBAL_ONLY);
    check(n == 0, what);
    used = 0;
    if ((f = fopen("T:sampler.out", "r")) != NULL) {
        fscanf(f, "%lf", &used);
        fclose(f);
    }
    text[0] = 0;
    if ((f = fopen(PROFILE, "r")) != NULL) {
        n = fread(text, 1, sizeof(text) - 1, f);
        text[n] = 0;
        fclose(f);
    }
    if (getenv("SHOW") != NULL)
        puts(text);
}

/* The time of the stacks with all of these, in this order */
static double
time_of(const char *a, const char *b, const char *c) {
    char line[4096];
    const char *p, *e, *q;
    double sum = 0;

    for (p = text; (e = strchr(p, '\n')) != NULL; p = e + 1) {
        size_t n = e - p < (int) sizeof(line) ? e - p : (int) sizeof(line) - 1;

        memcpy(line, p, n);
        line[n] = 0;
        if ((q = strstr(line, a)) != NULL && (q = strstr(q, b)) != NULL && strstr(q, c) != NULL)
            sum += strtod(strrchr(line, ' '), NULL);
    }
    return sum;
}

static int
near(double a, double b, double part) {
    if (a >= b * (1 - part) && a <= b * (1 + part))
        return 1;
    printf("  %.0f and not %.0f\n", a, b);
    return 0;
}

int
main(int argc, char **argv) {
    static const char *const rates[] = {"250", "50", "1000"};
    unsigned i;
    FILE *f;

    if (argc == 2)
        return child(argv[1]);
    setvbuf(stdout, NULL, _IONBF, 0);
    for (i = 0; i < 3; i++) {
        printf("%s times a second\n", rates[i]);
        run(argv[0], "split", rates[i]);
        check(near(time_of("", "", ""), used, 0.05), "all of the CPU time is there");
        check(near(time_of("main;", "spin_a", "leaf "), 900000, 0.1), "one place");
        check(near(time_of("main;", "spin_b", "leaf "), 300000, 0.15), "the other");
        /* What it used since the last look is counted where it is now: about a look for each time it goes to sleep */
        check(time_of("sleeps", "", "") < 3e6 / atoi(rates[i]), "sleep is none");
        check(time_of("spin_a", "spin_b", "") == 0 && time_of("spin_b", "spin_a", "") == 0, "no false calls");
    }
    run(argv[0], "threads", "250");
    check(near(time_of("", "", ""), used, 0.05), "all of the CPU time is there");
    check(near(time_of("threads;", "thread;spin_a", ""), 900000, 0.1), "two threads");
    check(near(time_of("main;", "spin_b", ""), 300000, 0.15), "and the main one");
    run(argv[0], "deep", "250");
    check(near(time_of("deep;deep;deep;deep", "spin_b", ""), 300000, 0.15), "a deep stack");
    run(argv[0], "many", "1000");
    check(near(time_of("", "", ""), used, 0.05), "threads that come and go");
    check(time_of("threads;(ended", "", "") > used / 10, "those nobody saw are named");

    /* Without the variable nothing is written; a file that cannot be written does no harm */
    remove(PROFILE);
    check(system("version >NIL:") == 0 && (f = fopen(PROFILE, "r")) == NULL, "off");
    SetVar("CLIB4_PROFILE", "RAM:no/such/drawer", -1, GVF_GLOBAL_ONLY);
    snprintf(text, sizeof(text), "%s >T:sampler.out split", argv[0]);
    check(SystemTags(text, TAG_DONE) == 0, "no such drawer");
    DeleteVar("CLIB4_PROFILE", GVF_GLOBAL_ONLY);
    puts(failed ? "FAILED" : "OK");
    return failed;
}
