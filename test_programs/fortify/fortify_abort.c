/*
 * _FORTIFY_SOURCE: how a program ends after an overflow. It starts itself,
 * with "overflow" or, with a handler for SIGABRT, with "handler".
 */
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MESSAGE "*** buffer overflow detected ***: terminated\n"
#define ERROR_FILE "fortify_error.tmp"

static char buffer[8];
static const char *volatile source = "a string of more than eight characters";
static int failed;

static void
check(int ok, const char *what) {
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        failed = 20;
}

static void
on_abort(int number) {
    static const char text[] = "the handler\n";

    (void) number;
    write(2, text, sizeof(text) - 1);
}

static void
at_exit(void) {
    static const char text[] = "atexit\n";

    write(2, text, sizeof(text) - 1);
}

static int
run_child(const char *self, const char *argument, char *text, size_t size) {
    char command[1000];
    int status;
    size_t length = 0;
    FILE *f;

    fflush(stdout);
    sprintf(command, "%s %s", self, argument);
    status = system(command);
    f = fopen(ERROR_FILE, "rb");
    if (f != NULL) {
        length = fread(text, 1, size - 1, f);
        fclose(f);
    }
    text[length] = '\0';
    remove(ERROR_FILE);
    return status;
}

int
main(int argc, char **argv) {
    static char text[1000];
    int status;

    if (argc > 1) {
        int fd = open(ERROR_FILE, O_RDWR | O_CREAT | O_TRUNC, 0644);

        dup2(fd, 2);
        atexit(at_exit);
        if (strcmp(argv[1], "handler") == 0)
            signal(SIGABRT, on_abort);
        strcpy(buffer, source);
        write(2, "went on\n", 8);
        return 0;
    }

    status = run_child(argv[0], "overflow", text, sizeof(text));
    check(status != 0, "an overflow ends the program with an error");
    check(strncmp(text, MESSAGE, strlen(MESSAGE)) == 0, "the message is first");
    check(strstr(text, "went on") == NULL, "nothing after the call happens");
    check(strstr(text, "atexit") == NULL, "no atexit() function is called");

    status = run_child(argv[0], "handler", text, sizeof(text));
    check(status != 0, "also with a handler for SIGABRT");
    check(strncmp(text, MESSAGE "the handler\n", strlen(MESSAGE "the handler\n")) == 0, "which is called after the message");
    check(strstr(text, "went on") == NULL, "nothing after the call happens then");

    return failed;
}
