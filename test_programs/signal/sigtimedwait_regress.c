/*
 * sigtimedwait_regress.c - sigtimedwait() checks.
 *
 * - timeouts of 0, 500 ns, 1 us, 200 ms and 1 s return -1 EAGAIN at about
 *   the right time
 * - a tv_nsec outside [0, 1000000000) gives EINVAL
 * - a pending blocked signal is taken at once, and its handler does not run
 * - a signal raised by another thread during the wait ends it
 * - SIGALRM of alarm() ends a wait for SIGALRM
 * - alarm() still works after all that
 *
 * Each line goes to stdout and, on AmigaOS, to the serial port. Exit 0 when
 * all checks pass.
 */

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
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
    IExec->DebugPrintF("[stw] %s\n", buf);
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

static volatile sig_atomic_t handled;

static void
on_signal(int sig) {
    (void) sig;
    handled++;
}

static void
timeout_case(long sec, long nsec, long expect_ms) {
    struct timespec to;
    sigset_t set;
    char what[128];
    long t0, ms;
    int r, e;

    sigemptyset(&set);
    sigaddset(&set, SIGUSR2);
    to.tv_sec = sec;
    to.tv_nsec = nsec;
    t0 = now_ms();
    errno = 0;
    r = sigtimedwait(&set, NULL, &to);
    e = errno;
    ms = now_ms() - t0;
    say("sigtimedwait(%ld s %ld ns) = %d errno %d after %ld ms", sec, nsec, r, e, ms);
    snprintf(what, sizeof(what), "sigtimedwait(%ld s %ld ns) gives EAGAIN after about %ld ms", sec, nsec, expect_ms);
    check(what, r == -1 && e == EAGAIN && ms >= expect_ms - 5 && ms < expect_ms + 250);
}

static void *
late_kill(void *arg) {
    (void) arg;
    usleep(200000);
    kill(getpid(), SIGUSR1);
    return NULL;
}

int
main(void) {
    struct timespec to;
    sigset_t set, old;
    siginfo_t info;
    pthread_t thread;
    long t0, ms;
    int r, e;

    signal(SIGUSR1, on_signal);
    signal(SIGUSR2, on_signal);
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    sigaddset(&set, SIGUSR2);
    sigprocmask(SIG_BLOCK, &set, &old);

    say("--- timeouts ---");
    timeout_case(0, 0, 0);
    timeout_case(0, 500, 0);
    timeout_case(0, 1000, 0);
    timeout_case(0, 200000000, 200);
    timeout_case(1, 0, 1000);

    say("--- bad timeouts ---");
    to.tv_sec = 0;
    to.tv_nsec = 1000000000;
    errno = 0;
    r = sigtimedwait(&set, NULL, &to);
    check("tv_nsec 1000000000 gives EINVAL", r == -1 && errno == EINVAL);
    to.tv_nsec = -1;
    errno = 0;
    r = sigtimedwait(&set, NULL, &to);
    check("tv_nsec -1 gives EINVAL", r == -1 && errno == EINVAL);

    say("--- a pending signal ---");
    handled = 0;
    raise(SIGUSR2);
    to.tv_sec = 1;
    to.tv_nsec = 0;
    t0 = now_ms();
    memset(&info, 0, sizeof(info));
    r = sigtimedwait(&set, &info, &to);
    ms = now_ms() - t0;
    say("sigtimedwait() after raise(SIGUSR2) = %d (si_signo %d) after %ld ms, handler ran %d", r, info.si_signo, ms, (int) handled);
    check("the pending SIGUSR2 is taken at once, without its handler", r == SIGUSR2 && info.si_signo == SIGUSR2 && ms < 100 && handled == 0);
    to.tv_sec = 0;
    to.tv_nsec = 0;
    r = sigtimedwait(&set, NULL, &to);
    check("and it is no longer pending", r == -1 && errno == EAGAIN);

    say("--- a signal from another thread ---");
    handled = 0;
    to.tv_sec = 3;
    to.tv_nsec = 0;
    t0 = now_ms();
    r = pthread_create(&thread, NULL, late_kill, NULL);
    if (r == 0) {
        r = sigtimedwait(&set, NULL, &to);
        e = errno;
        ms = now_ms() - t0;
        pthread_join(thread, NULL);
        say("sigtimedwait(3 s) with a kill() after 200 ms = %d errno %d after %ld ms", r, e, ms);
        check("a signal raised by another thread ends the wait", r == SIGUSR1 && ms >= 190 && ms < 1000 && handled == 0);
    } else {
        check("pthread_create()", 0);
    }

    say("--- SIGALRM ---");
    sigemptyset(&set);
    sigaddset(&set, SIGALRM);
    sigprocmask(SIG_BLOCK, &set, NULL);
    to.tv_sec = 3;
    to.tv_nsec = 0;
    t0 = now_ms();
    alarm(1);
    r = sigtimedwait(&set, NULL, &to);
    ms = now_ms() - t0;
    say("sigtimedwait(SIGALRM, 3 s) with alarm(1) = %d after %ld ms", r, ms);
    check("alarm() ends a wait for SIGALRM", r == SIGALRM && ms >= 950 && ms < 1500);
    sigprocmask(SIG_UNBLOCK, &set, NULL);

    say("--- alarm() afterwards ---");
    signal(SIGALRM, on_signal);
    handled = 0;
    alarm(1);
    t0 = now_ms();
    while (handled == 0 && now_ms() - t0 < 3000)
        usleep(20000);
    ms = now_ms() - t0;
    check("alarm() still raises SIGALRM after sigtimedwait()", handled == 1 && ms < 1500);

    sigprocmask(SIG_SETMASK, &old, NULL);
    say("sigtimedwait_regress done: %d passed, %d failed", passes, failures);
    return failures ? 5 : 0;
}
