/*
 * itimer_regress.c - setitimer()/alarm()/getitimer() checks.
 *
 * - a one-shot timer (it_interval 0 0) raises SIGALRM once, and getitimer()
 *   says it is disarmed afterwards
 * - alarm() works again after that, after alarm(0), and after a SIGALRM
 *   without a handler (SIG_DFL interrupts usleep())
 * - a handled SIGALRM ends sleep(), which returns the seconds left
 * - alarm() returns the seconds that were left
 * - a periodic timer ticks N times, then setitimer() with 0 0 stops it
 * - a handler may arm the timer again with setitimer()
 * - usleep() after a SIGALRM sleeps its full time
 * - ualarm() takes values of a second or more
 *
 * Each line goes to stdout and, on AmigaOS, to the serial port. Exit 0 when
 * all checks pass.
 */

#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/time.h>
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
    IExec->DebugPrintF("[itimer] %s\n", buf);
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

static volatile sig_atomic_t alarms;
static volatile long first_alarm_ms;

static void
on_alarm(int sig) {
    (void) sig;
    if (alarms == 0)
        first_alarm_ms = now_ms();
    alarms++;
}

/* Sleep ms in small steps, whatever interrupts usleep() */
static void
wait_ms(long ms) {
    long end = now_ms() + ms;

    while (now_ms() < end)
        usleep(20000);
}

static volatile sig_atomic_t rearms;

static void
on_alarm_rearm(int sig) {
    struct itimerval it;

    (void) sig;
    alarms++;
    if (++rearms < 3) {
        memset(&it, 0, sizeof(it));
        it.it_value.tv_usec = 100000;
        setitimer(ITIMER_REAL, &it, NULL);
    }
}

int
main(void) {
    struct itimerval it, cur;
    long t0, ms;
    unsigned left;
    int r, ticks;

    say("--- one-shot setitimer ---");
    signal(SIGALRM, on_alarm);
    memset(&it, 0, sizeof(it));
    it.it_value.tv_usec = 300000;
    alarms = 0;
    t0 = now_ms();
    r = setitimer(ITIMER_REAL, &it, NULL);
    wait_ms(1500);
    ms = first_alarm_ms - t0;
    say("setitimer(300 ms one-shot) = %d: %d SIGALRM in 1.5 s, the first after %ld ms", r, (int) alarms, ms);
    check("a one-shot timer raises SIGALRM exactly once", r == 0 && alarms == 1);
    check("the one-shot SIGALRM comes after about 300 ms", ms >= 290 && ms < 600);
    r = getitimer(ITIMER_REAL, &cur);
    check("getitimer() says disarmed after the one-shot", r == 0 &&
          cur.it_value.tv_sec == 0 && cur.it_value.tv_usec == 0);

    say("--- alarm() ---");
    alarms = 0;
    t0 = now_ms();
    left = alarm(1);
    check("alarm(1) after an expired timer returns 0", left == 0);
    r = getitimer(ITIMER_REAL, &cur);
    say("getitimer() right after alarm(1): %ld s %ld us", (long) cur.it_value.tv_sec, (long) cur.it_value.tv_usec);
    check("getitimer() gives the time left, at most 1 s", r == 0 &&
          ((cur.it_value.tv_sec == 0 && cur.it_value.tv_usec > 800000) ||
           (cur.it_value.tv_sec == 1 && cur.it_value.tv_usec == 0)));
    wait_ms(2000);
    ms = first_alarm_ms - t0;
    say("alarm(1): %d SIGALRM in 2 s, after %ld ms", (int) alarms, ms);
    check("alarm(1) raises SIGALRM exactly once", alarms == 1 && ms >= 990 && ms < 1400);

    alarms = 0;
    alarm(1);
    wait_ms(1500);
    check("alarm(1) works a second time", alarms == 1);

    alarms = 0;
    alarm(5);
    usleep(100000);
    left = alarm(0);
    say("alarm(0) after alarm(5) returned %u", left);
    check("alarm(0) returns the seconds left", left == 5 || left == 4);
    wait_ms(1000);
    check("alarm(0) cancels", alarms == 0);

    alarms = 0;
    alarm(1);
    wait_ms(1500);
    check("alarm(1) works after alarm(0)", alarms == 1);

    t0 = now_ms();
    usleep(300000);
    ms = now_ms() - t0;
    say("usleep(300 ms) after a SIGALRM took %ld ms", ms);
    check("usleep() after a SIGALRM sleeps its full time", ms >= 290);

    say("--- sleep() and usleep() ended by SIGALRM ---");
    t0 = now_ms();
    alarms = 0;
    alarm(1);
    left = sleep(4);
    ms = now_ms() - t0;
    say("sleep(4) with alarm(1) and a handler returned %u after %ld ms", left, ms);
    check("a handled SIGALRM ends sleep() with the seconds left", alarms == 1 && left == 3 && ms >= 950 && ms < 1500);

    /* Without a handler, sleep() would end the program (the default action);
       usleep() returns EINTR */
    signal(SIGALRM, SIG_DFL);
    t0 = now_ms();
    alarm(1);
    errno = 0;
    r = usleep(3000000);
    ms = now_ms() - t0;
    say("usleep(3 s) with alarm(1) and SIG_DFL = %d errno %d after %ld ms", r, errno, ms);
    check("SIG_DFL SIGALRM interrupts usleep() with EINTR", r == -1 && errno == EINTR && ms >= 950 && ms < 1500);
    t0 = now_ms();
    alarm(1);
    errno = 0;
    r = usleep(3000000);
    ms = now_ms() - t0;
    say("again: usleep(3 s) = %d errno %d after %ld ms", r, errno, ms);
    check("and a second time (SIGALRM is not left blocked)", r == -1 && errno == EINTR && ms >= 950 && ms < 1500);

    say("--- periodic setitimer ---");
    signal(SIGALRM, on_alarm);
    alarms = 0;
    memset(&it, 0, sizeof(it));
    it.it_value.tv_usec = 100000;
    it.it_interval.tv_usec = 100000;
    t0 = now_ms();
    r = setitimer(ITIMER_REAL, &it, NULL);
    while (alarms < 5 && now_ms() - t0 < 3000)
        usleep(10000);
    ms = now_ms() - t0;
    r |= getitimer(ITIMER_REAL, &cur);
    check("getitimer() of a periodic timer gives its interval", r == 0 &&
          cur.it_interval.tv_sec == 0 && cur.it_interval.tv_usec == 100000);
    memset(&it, 0, sizeof(it));
    r |= setitimer(ITIMER_REAL, &it, NULL);
    ticks = alarms;
    say("periodic 100 ms: %d ticks in %ld ms, then cancelled", ticks, ms);
    check("a periodic timer ticks 5 times in about 500 ms", r == 0 && ticks == 5 && ms >= 480 && ms < 900);
    wait_ms(500);
    say("ticks 500 ms after the cancel: %d", (int) alarms);
    check("setitimer(0 0) stops a periodic timer", alarms == ticks);

    say("--- a handler arms the timer again ---");
    signal(SIGALRM, on_alarm_rearm);
    alarms = 0;
    rearms = 0;
    memset(&it, 0, sizeof(it));
    it.it_value.tv_usec = 100000;
    setitimer(ITIMER_REAL, &it, NULL);
    wait_ms(1000);
    say("handler re-armed: %d SIGALRM", (int) alarms);
    check("setitimer() in the handler arms it again", alarms == 3);
    r = getitimer(ITIMER_REAL, &cur);
    check("and it is disarmed at the end", r == 0 &&
          cur.it_value.tv_sec == 0 && cur.it_value.tv_usec == 0);

    say("--- ualarm() of a second or more ---");
    {
        useconds_t u;
        long t;

        signal(SIGALRM, on_alarm);
        alarms = 0;
        t = now_ms();
        u = ualarm(1500000, 0);
        check("ualarm(1500000, 0) is taken (1 s 500000 us)", u == 0);
        wait_ms(2200);
        say("ualarm(1.5 s): %d SIGALRM, the first after %ld ms", (int) alarms, first_alarm_ms - t);
        check("ualarm(1.5 s) raises SIGALRM once, after about 1.5 s", alarms == 1 &&
              first_alarm_ms - t >= 1450 && first_alarm_ms - t < 1900);
        ualarm(1200000, 0);
        u = ualarm(0, 0);
        say("ualarm(0, 0) after ualarm(1.2 s) returned %lu", (unsigned long) u);
        check("ualarm(0, 0) returns the microseconds left", u > 1000000 && u <= 1200000);
    }

    say("--- errors ---");
    memset(&it, 0, sizeof(it));
    it.it_value.tv_usec = 1000000;
    errno = 0;
    r = setitimer(ITIMER_REAL, &it, NULL);
    check("setitimer() with tv_usec 1000000 gives EINVAL", r == -1 && errno == EINVAL);

    say("itimer_regress done: %d passed, %d failed", passes, failures);
    return failures ? 5 : 0;
}
