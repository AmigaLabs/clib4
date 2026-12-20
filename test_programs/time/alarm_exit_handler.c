/*
 * alarm_exit_handler.c - exit() in a SIGALRM handler ends the program.
 *
 * The handler runs on the timer process. Its exit() must end the program with
 * its value, from pause() or from a busy loop that calls printf(), and not
 * leave the program hanging at its end.
 *
 * Usage: alarm_exit_handler [pause|loop]. Run it from the Shell and check
 * that the return code is 3 (echo $RC).
 */

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef __amigaos4__
#include <proto/exec.h>
#endif

static void
on_alarm(int sig) {
    (void) sig;
    printf("SIGALRM: exit(3)\n");
#ifdef __amigaos4__
    IExec->DebugPrintF("[alarmexit] handler: exit(3)\n");
#endif
    exit(3);
}

int
main(int argc, char **argv) {
    int loop = argc > 1 && strcmp(argv[1], "loop") == 0;
    int i;

    signal(SIGALRM, on_alarm);
    alarm(1);
    if (loop) {
        /* stdio checks for an exit asked by another process */
        for (i = 0; i < 1000; i++) {
            printf(".");
            fflush(stdout);
            usleep(10000);
        }
    } else {
        for (i = 0; i < 10; i++)
            pause();
    }
    printf("\nFAIL: still running\n");
#ifdef __amigaos4__
    IExec->DebugPrintF("[alarmexit] FAIL: still running\n");
#endif
    return 0;
}
