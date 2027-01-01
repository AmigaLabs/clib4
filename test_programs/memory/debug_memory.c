/*
 * The help for finding memory errors: CLIB4_MEMORY_ALLOCATOR=5 and 6 (closed pages around allocations) and
 * CLIB4_LEAK_CHECK=1. Runs itself once for each error and looks at the report. Needs T: and a Shell.
 *
 *   debug_memory            all cases
 *   debug_memory crash N    an access to closed memory that nobody catches: ends in the system's crash report
 */
#define __USE_INLINE__
#include <proto/dos.h>
#include <proto/exec.h>
#include <exec/interrupts.h>

#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/socket.h>
#include <unistd.h>

#define REPORT "T:debug_memory.txt"

static volatile uint32 faults, fault_at;

/* Instead of the report: count, and go on behind the access */
static ULONG
skip(struct ExceptionContext *context, struct ExecBase *SysBase, APTR data) {
    (void) SysBase;
    (void) data;
    faults++;
    fault_at = context->dar;
    context->ip += 4;
    return TRUE;
}

/* 1 if an access to P is stopped */
static __attribute__((noinline)) int
stops(volatile char *p, int write) {
    uint32 before = faults;

    if (write)
        *p = 1;
    else
        (void) *p;
    return faults == before + 1 && fault_at == (uint32) p;
}

#define want(what) do { if (!(what)) { printf("line %d: not so: %s\n", __LINE__, #what); exit(3); } } while (0)

static void
new_trap(void) {
    free(malloc(1)); /* the library sets its own first */
    SetTaskTrap(TRAPNUM_DATA_SEGMENT_VIOLATION, skip, NULL);
}

static void *
in_thread(void *p) {
    new_trap();
    want(stops((char *) p + 64, 1));
    return NULL;
}

/* Returns 0 if each access is stopped that has to be, and no other. */
static int
closed(int before) {
    static const size_t sizes[] = {16, 32, 160, 4080, 4096, 4112, 8192, 100000, 1000000};
    unsigned i, k;
    char *p, *q;
    pthread_t t;

    new_trap();
    for (i = 0; i < sizeof(sizes) / sizeof(*sizes); i++) {
        p = malloc(sizes[i]);
        want(((uintptr_t) p & 15) == 0);
        for (k = 0; k < sizes[i]; k += 7)
            want(p[k] == (char) 0xA1);
        memset(p, 1, sizes[i]);
        want(faults == 2 * i * 4);
        if (before) {
            want(stops(p - 1, 1) && stops(p - 4096, 0));
        } else {
            want(stops(p + sizes[i], 1) && stops(p + sizes[i] + 4095, 0));
        }
        q = realloc(p, sizes[i] + 16);
        want(q != NULL && q != p && q[0] == 1 && q[sizes[i] - 1] == 1 && q[sizes[i]] == (char) 0xA1);
        want(malloc_usable_size(q) == sizes[i] + 16);
        want(stops(p, 0) && stops(p + sizes[i] - 1, 1)); /* the old one */
        free(q);
        want(stops(q, 1) && stops(q + sizes[i], 0));
        faults -= 2 - 0;
        faults = 2 * (i + 1) * 4;
    }
    p = calloc(4, 16);
    want(p[0] == 0 && p[63] == 0);
    if (!before) {
        pthread_create(&t, NULL, in_thread, p);
        pthread_join(t, NULL);
    }
    for (k = 16; k <= 65536; k *= 2) {
        want(posix_memalign((void **) &q, k, 100) == 0 && ((uintptr_t) q & (k - 1)) == 0);
        memset(q, 0, 100);
        free(q);
    }
    /* Too large to be rounded up: refused before the system is asked, which would throw out libraries to find it */
    errno = 0;
    want(malloc(0xFFFFFFF0u) == NULL && errno == ENOMEM);
    free(p);
    free(NULL);
    return 0;
}

static void
aborted(int signal) {
    (void) signal;
    _exit(7);
}

static char *kept;
static volatile int three = 3; /* one call, not three */
static struct link { struct link *next; } *chain;

static __attribute__((noinline)) char *
lose_here(size_t size) {
    return malloc(size);
}

static void *
gives(void *unused) {
    (void) unused;
    return malloc(50);
}

static __attribute__((noinline)) int
child(const char *what) {
    char *p = malloc(100), *q;
    pthread_t t;
    void *r;
    int i, fd;

    signal(SIGABRT, aborted);
    if (!strcmp(what, "closed5"))
        return free(p), closed(0);
    if (!strcmp(what, "closed6"))
        return free(p), closed(1);
    if (!strcmp(what, "twice"))
        free(p), free(p);
    else if (!strcmp(what, "realloc"))
        free(p), q = realloc(p, 10);
    else if (!strcmp(what, "inside"))
        free(p + 16);
    else if (!strcmp(what, "foreign"))
        free(&kept);
    else if (!strcmp(what, "after"))
        p[100 + 11] = 0, free(p);
    else if (!strcmp(what, "before"))
        p[-1] = 0, free(p);
    else if (!strcmp(what, "left"))
        return p[101] = 0, 0;
    else if (!strcmp(what, "none"))
        return free(p), 0;
    else if (!strcmp(what, "lost")) {
        free(p);
        for (i = 0; i < three; i++)
            lose_here(1000);
        strdup("twelve chars");
        return 0;
    } else if (!strcmp(what, "kept")) {
        kept = p + 99; /* into it */
        for (i = 0; i < 5; i++) {
            struct link *l = malloc(sizeof(*l));
            l->next = chain;
            chain = l;
        }
        return 0;
    } else if (!strcmp(what, "things")) {
        free(p);
        fd = open("T:debug_memory.tmp", O_CREAT | O_RDWR, 0600);
        socket(AF_INET, SOCK_STREAM, 0);
        AllocSignal(-1);
        close(fd);
        open("T:debug_memory.tmp", O_RDONLY);
        return 0;
    } else if (!strcmp(what, "moved")) {
        for (i = 1; i < 200; i++)
            p = realloc(p, i * 37);
        free(p);
        q = calloc(3, 5);
        free(q);
        posix_memalign((void **) &q, 4096, 10);
        free(q);
        return 0;
    } else if (!strcmp(what, "all")) {
        printf("%s and %d\n", "text", 5);
        fprintf(stderr, "%.3f\n", 1.5);
        fclose(fopen("T:debug_memory.tmp", "w"));
        setenv("A", "b", 1);
        pthread_create(&t, NULL, gives, NULL);
        pthread_join(t, &r);
        free(r);
        free(p);
        return 0;
    }
    return 9; /* it was not noticed */
}

static int failed;
static const char *only;

static void
run(const char *self, const char *what, const char *allocator, const char *leaks, int code, const char *const *texts) {
    static char text[16384];
    char line[300];
    FILE *f;
    size_t n;
    int got, bad = 0;
    time_t began = time(NULL);

    SetVar("CLIB4_MEMORY_ALLOCATOR", allocator, strlen(allocator), GVF_GLOBAL_ONLY);
    SetVar("CLIB4_LEAK_CHECK", leaks, strlen(leaks), GVF_GLOBAL_ONLY);
    snprintf(line, sizeof(line), "%s >" REPORT " *>< %s", self, what);
    got = SystemTags(line, TAG_DONE);
    SetVar("CLIB4_MEMORY_ALLOCATOR", "2", 1, GVF_GLOBAL_ONLY);
    SetVar("CLIB4_LEAK_CHECK", "0", 1, GVF_GLOBAL_ONLY);
    f = fopen(REPORT, "r");
    n = f != NULL ? fread(text, 1, sizeof(text) - 1, f) : 0;
    text[n] = 0;
    if (f != NULL)
        fclose(f);
    if (got != code) {
        printf("  returns %d and not %d\n", got, code);
        bad = 1;
    }
    /* In this order; "!..." must not be there; "=" nothing at all */
    for (const char *at = text; *texts != NULL; texts++) {
        if (**texts == '!' ? strstr(text, *texts + 1) != NULL : **texts == '=' ? n != 0 : (at = strstr(at, *texts)) == NULL) {
            printf("  not as it should be: \"%s\"\n", *texts);
            bad = 1;
            break;
        }
    }
    printf("%s: %s, allocator %s, leak check %s (%ld s)\n", bad ? "FAIL" : "PASS", what, allocator, leaks, (long) (time(NULL) - began));
    if (bad || getenv("SHOW") != NULL)
        printf("%s\n", text);
    failed |= bad;
}

#define RUN(what, allocator, leaks, code, ...) \
    if (only == NULL || strchr(only, *allocator) != NULL) run(argv[0], what, allocator, leaks, code, (const char *const[]) {__VA_ARGS__, NULL})

int
main(int argc, char **argv) {
    if (argc == 3) {
        char *p = malloc(100);
        if (argv[2][0] == '1')
            p[112] = 1;
        else if (argv[2][0] == '2')
            free(p), printf("%d\n", p[5]);
        return 0;
    }
    if (argc == 2)
        return child(argv[1]);
    setvbuf(stdout, NULL, _IONBF, 0);
    only = getenv("ONLY"); /* these allocators */

    RUN("closed5", "5", "0", 0, "=");
    RUN("closed6", "6", "0", 0, "=");
    RUN("twice", "5", "0", 7, "freed twice", "is 0 bytes into the 100 bytes at", "allocated by:", "child", "freed by:", "child", "now from:", "child");
    RUN("realloc", "5", "0", 7, "freed twice", "now from:", "child");
    RUN("inside", "5", "0", 7, "which malloc() did not return", "is 16 bytes into the 100 bytes", "allocated by:", "child", "now from:");
    RUN("foreign", "5", "0", 7, "which malloc() did not return", "now from:", "!allocated by");
    RUN("after", "5", "0", 7, "found when it was freed", "is 11 bytes after the 100 bytes", "now from:");
    RUN("after", "6", "0", 7, "found when it was freed", "is 11 bytes after the 100 bytes");
    RUN("before", "5", "0", 7, "found when it was freed", "is 1 bytes before the 100 bytes");
    RUN("left", "5", "0", 0, "written that is not the program's", "is 1 bytes after the 100 bytes", "allocated by:", "child");
    for (const char *const *a = (const char *const[]) {"1", "2", "3", "4", "5", "6", NULL}; *a != NULL; a++) {
        RUN("none", *a, "0", 0, "=");
        RUN("none", *a, "1", 0, "=");
        RUN("moved", *a, "1", 0, "=");
        RUN("all", *a, "1", 0, "1.500", "!lost");
        RUN("lost", *a, "0", 0, "=");
        RUN("lost", *a, "1", 0, "3013 bytes in 4 allocations were lost", "3000 bytes in 3 allocations, by:", "lose_here",
            "child", "13 bytes in 1 allocations, by:", "child", "!not freed, but");
        RUN("kept", *a, "1", 0, "120 bytes in 6 allocations were not freed, but pointers to them were there", "!lost");
    }
    RUN("things", "2", "1", 0, "file 3 was not closed", "socket 4 was not closed", "signals were not freed", "!lost");
    puts(failed ? "FAILED" : "OK");
    return failed;
}
