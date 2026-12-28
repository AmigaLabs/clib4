/*
 * kill_wake.c - kill() from another program wakes a waiting clib4 program.
 *
 * The parent popen()s this same program as a child for each wait below. The
 * child tells its pid, then waits for SIGUSR1:
 *
 *   sigtimedwait  sigtimedwait() of 30 s for a blocked SIGUSR1: returns it,
 *                 its handler does not run
 *   pause         pause(): handler runs, -1 EINTR
 *   sigsuspend    SIGUSR1 blocked, sigsuspend() of an empty mask: handler
 *                 runs, -1 EINTR
 *   usleep        usleep() of 10 s: handler runs, -1 EINTR
 *   nanosleep     nanosleep() of 10 s: handler runs, -1 EINTR
 *   sleep         sleep(10): handler runs, returns the seconds left
 *   poll          poll() without timeout on an empty pipe(): handler runs,
 *                 -1 EINTR
 *   ignored       pause() with SIGUSR1 ignored, then SIGUSR2 (handled): the
 *                 ignored signal must not end the wait, the second one does
 *   stw_eintr     sigtimedwait() of 30 s for SIGUSR2 only; SIGUSR1 (not in
 *                 the set, handled) ends it with -1 EINTR and its handler runs
 *
 * nanosleep must also give the time that was left in rem (9 s and more of
 * its 10). And "stale": the kill() comes while the child is busy (its
 * handler runs from isatty()'s check); a select() on a socket alone of 1 s
 * after that must time out (0), not end at once with EINTR because of the
 * wake bit that kill() left set.
 *
 * The parent kill()s the child 200 ms after it is ready and checks that the
 * child woke within 100 ms of the kill (or of the start of its wait, if it
 * got there after the kill). A child that does not wake is ended
 * with SIGTERM after 1.5 s (the check fails).
 *
 * Run it with the path it is in (it starts itself again by argv[0]), e.g.
 * SYS:c4t/kill_wake. Each line goes to stdout and, on AmigaOS, to the serial
 * port. Exit 0 when all checks pass.
 */

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#ifdef __amigaos4__
#include <proto/exec.h>
#endif

static int failures, passes;

static void
say(const char *fmt, ...) {
    char buf[256];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    printf("%s\n", buf);
    fflush(stdout);
#ifdef __amigaos4__
    IExec->DebugPrintF("[kw] %s\n", buf);
#endif
}

static void
check(const char *what, int ok) {
    say("%s: %s", ok ? "PASS" : "FAIL", what);
    if (ok)
        passes++;
    else
        failures++;
}

static long
now_ms(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long) ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static volatile int handler_runs;
static long entered;
static volatile int handler_sig;

static void
on_signal(int sig) {
    handler_runs++;
    handler_sig = sig;
}

/* The child: wait as told, then report "WOKE rc errno handler_runs ms" */
static int
child(const char *mode) {
    long woke;
    int rc = 0, err = 0;

    signal(SIGUSR1, on_signal);
    signal(SIGUSR2, on_signal);

    if (strcmp(mode, "sigtimedwait") == 0) {
        sigset_t set;
        struct timespec ts = {30, 0};

        sigemptyset(&set);
        sigaddset(&set, SIGUSR1);
        sigprocmask(SIG_BLOCK, &set, NULL);
        printf("READY %d\n", (int) getpid());
        fflush(stdout);
        entered = now_ms();
        rc = sigtimedwait(&set, NULL, &ts);
        err = errno;
    } else if (strcmp(mode, "pause") == 0) {
        printf("READY %d\n", (int) getpid());
        fflush(stdout);
        entered = now_ms();
        rc = pause();
        err = errno;
    } else if (strcmp(mode, "sigsuspend") == 0) {
        sigset_t set, empty;

        sigemptyset(&set);
        sigaddset(&set, SIGUSR1);
        sigemptyset(&empty);
        sigprocmask(SIG_BLOCK, &set, NULL);
        printf("READY %d\n", (int) getpid());
        fflush(stdout);
        entered = now_ms();
        rc = sigsuspend(&empty);
        err = errno;
    } else if (strcmp(mode, "usleep") == 0) {
        printf("READY %d\n", (int) getpid());
        fflush(stdout);
        entered = now_ms();
        rc = usleep(10000000);
        err = errno;
    } else if (strcmp(mode, "nanosleep") == 0) {
        struct timespec ts = {10, 0};

        printf("READY %d\n", (int) getpid());
        fflush(stdout);
        entered = now_ms();
        struct timespec left = {0, 0};

        rc = nanosleep(&ts, &left);
        err = errno;
        /* Interrupted after about 200 ms: 9.x s left */
        if (rc == -1 && !(left.tv_sec == 9 && left.tv_nsec >= 0 && left.tv_nsec < 1000000000L)) {
            printf("REM %ld %ld\n", (long) left.tv_sec, (long) left.tv_nsec);
            rc = -9;
        }
    } else if (strcmp(mode, "sleep") == 0) {
        printf("READY %d\n", (int) getpid());
        fflush(stdout);
        entered = now_ms();
        rc = (int) sleep(10);
        err = errno;
    } else if (strcmp(mode, "poll") == 0) {
        int fds[2];
        struct pollfd pfd;

        if (pipe(fds) != 0) {
            printf("WOKE -2 %d 0 0\n", errno);
            return 1;
        }
        pfd.fd = fds[0];
        pfd.events = POLLIN;
        pfd.revents = 0;
        printf("READY %d\n", (int) getpid());
        fflush(stdout);
        entered = now_ms();
        rc = poll(&pfd, 1, -1);
        err = errno;
    } else if (strcmp(mode, "stw_eintr") == 0) {
        sigset_t set;
        struct timespec ts = {30, 0};

        sigemptyset(&set);
        sigaddset(&set, SIGUSR2);
        sigprocmask(SIG_BLOCK, &set, NULL);
        printf("READY %d\n", (int) getpid());
        fflush(stdout);
        entered = now_ms();
        rc = sigtimedwait(&set, NULL, &ts);
        err = errno;
    } else if (strcmp(mode, "stale") == 0) {
        int s = socket(AF_INET, SOCK_DGRAM, 0);
        struct sockaddr_in sa;
        struct timeval tv = {1, 0};
        fd_set rfds;
        long t0;

        if (s < 0) {
            printf("WOKE -5 %d 0 0 0 0\n", errno);
            return 1;
        }
        memset(&sa, 0, sizeof(sa));
        sa.sin_family = AF_INET;
        sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        sa.sin_port = 0;
        bind(s, (struct sockaddr *) &sa, sizeof(sa));
        printf("READY %d\n", (int) getpid());
        fflush(stdout);
        /* Busy, not waiting, while the kill() comes: isatty() checks for
           pending signals, so the handler runs here */
        t0 = now_ms();
        while (now_ms() - t0 < 600)
            (void) isatty(0);
        FD_ZERO(&rfds);
        FD_SET(s, &rfds);
        entered = now_ms();
        rc = select(s + 1, &rfds, NULL, NULL, &tv);
        err = errno;
        close(s);
    } else if (strcmp(mode, "ignored") == 0) {
        signal(SIGUSR1, SIG_IGN);
        printf("READY %d\n", (int) getpid());
        fflush(stdout);
        entered = now_ms();
        rc = pause();
        err = errno;
    } else {
        printf("WOKE -3 0 0 0\n");
        return 1;
    }

    woke = now_ms();
    printf("WOKE %d %d %d %ld %d %ld\n", rc, err, handler_runs, woke, handler_sig, entered);
    fflush(stdout);
    return 0;
}

/* Run one child in mode and check what it reports. want_rc -2: more than 0 */
static void
run(const char *self, const char *mode, int want_rc, int want_errno, int want_runs) {
    char cmd[512], line[256], what[160];
    FILE *fp;
    int pid = 0, rc = 0, err = 0, runs = 0, sig = 0, n;
    long kill_ms, woke_ms = 0, entered_ms = 0, delta;
    int ignored = strcmp(mode, "ignored") == 0;
    int stale = strcmp(mode, "stale") == 0;

    snprintf(cmd, sizeof(cmd), "%s child %s", self, mode);
    fp = popen(cmd, "r");
    if (fp == NULL) {
        snprintf(what, sizeof(what), "%s: popen(\"%.60s\") (%s)", mode, cmd, strerror(errno));
        check(what, 0);
        return;
    }

    if (fgets(line, sizeof(line), fp) == NULL || sscanf(line, "READY %d", &pid) != 1 || pid <= 0) {
        snprintf(what, sizeof(what), "%s: child did not start (\"%.60s\")", mode, line);
        check(what, 0);
        pclose(fp);
        return;
    }

    usleep(200000);
    if (ignored) {
        /* Ignored: must not wake it */
        kill(pid, SIGUSR1);
        usleep(300000);
    }
    kill_ms = now_ms();
    if (kill(pid, ignored ? SIGUSR2 : SIGUSR1) != 0) {
        snprintf(what, sizeof(what), "%s: kill(%d) (%s)", mode, pid, strerror(errno));
        check(what, 0);
    }

    /* Not woken by then: end it, so that the read below returns */
    usleep(stale ? 2500000 : 1500000);
    kill(pid, SIGTERM);

    line[0] = '\0';
    while (fgets(line, sizeof(line), fp) != NULL) {
        if (strncmp(line, "WOKE", 4) == 0)
            break;
        line[0] = '\0';
    }
    pclose(fp);

    n = sscanf(line, "WOKE %d %d %d %ld %d %ld", &rc, &err, &runs, &woke_ms, &sig, &entered_ms);
    if (n != 6) {
        snprintf(what, sizeof(what), "%s: woken by kill() (no report: not woken)", mode);
        check(what, 0);
        return;
    }

    if (stale) {
        if (rc == -5) {
            say("SKIP: stale: no socket (errno %d)", err);
            return;
        }
        snprintf(what, sizeof(what), "stale: select() returned %d errno %d after %ld ms (want 0 after ~1000)", rc,
                 rc == -1 ? err : 0, woke_ms - entered_ms);
        check(what, rc == 0 && woke_ms - entered_ms >= 900);
        snprintf(what, sizeof(what), "stale: handler ran %d time(s) while busy (want 1)", runs);
        check(what, runs == 1);
        return;
    }

    /* From the kill(), or from the start of the wait if the child got
       there later (then the signal was pending already) */
    delta = woke_ms - (entered_ms > kill_ms ? entered_ms : kill_ms);
    snprintf(what, sizeof(what), "%s: woken %ld ms after kill() (want <= 100; wait began %ld ms %s it)", mode,
             delta, entered_ms > kill_ms ? entered_ms - kill_ms : kill_ms - entered_ms,
             entered_ms > kill_ms ? "after" : "before");
    check(what, delta >= 0 && delta <= 100);

    if (want_rc == -2) /* sleep(): seconds left, more than 0 */
        snprintf(what, sizeof(what), "%s: returned %d (want > 0)", mode, rc);
    else
        snprintf(what, sizeof(what), "%s: returned %d errno %d (want %d errno %d)", mode, rc,
                 rc == -1 ? err : 0, want_rc, want_errno);
    check(what, want_rc == -2 ? rc > 0 : (rc == want_rc && (rc != -1 || err == want_errno)));

    snprintf(what, sizeof(what), "%s: handler ran %d time(s), signal %d (want %d, %d)", mode, runs, sig,
             want_runs, want_runs ? (ignored ? SIGUSR2 : SIGUSR1) : 0);
    check(what, runs == want_runs && (want_runs == 0 || sig == (ignored ? SIGUSR2 : SIGUSR1)));
}

int
main(int argc, char **argv) {
    if (argc >= 3 && strcmp(argv[1], "child") == 0)
        return child(argv[2]);

    say("kill_wake: kill() wakes a waiting program");

    run(argv[0], "sigtimedwait", SIGUSR1, 0, 0);
    run(argv[0], "pause", -1, EINTR, 1);
    run(argv[0], "sigsuspend", -1, EINTR, 1);
    run(argv[0], "usleep", -1, EINTR, 1);
    run(argv[0], "nanosleep", -1, EINTR, 1);
    run(argv[0], "sleep", -2, 0, 1);
    run(argv[0], "poll", -1, EINTR, 1);
    run(argv[0], "ignored", -1, EINTR, 1);
    run(argv[0], "stw_eintr", -1, EINTR, 1);
    run(argv[0], "stale", 0, 0, 1);

    say("kill_wake: %d passed, %d failed", passes, failures);
    return failures != 0;
}
