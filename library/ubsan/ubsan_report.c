/*
 * $Id: ubsan_report.c,v 1.0 2026-12-31 12:00:00 clib4devs Exp $
 *
 * The frame of a report: its options (UBSAN_OPTIONS), whether the place was
 * reported before, the lock that keeps two reports apart, and the end of the
 * program if the report is fatal.
 */
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ubsan_internal.h"

static int
is_separator(char c) {
    return c == ':' || c == ',' || c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static int
is_word(const char *start, size_t length, const char *word) {
    return strlen(word) == length && strncmp(start, word, length) == 0;
}

static void
parse_bool(const char *start, size_t length, int *result) {
    if (is_word(start, length, "1") || is_word(start, length, "yes") || is_word(start, length, "true"))
        *result = 1;
    else if (is_word(start, length, "0") || is_word(start, length, "no") || is_word(start, length, "false"))
        *result = 0;
}

static void
parse_number(const char *start, size_t length, int *result) {
    int n = 0;
    size_t i;

    if (length == 0 || length > 9)
        return;

    for (i = 0; i < length; i++) {
        if (start[i] < '0' || start[i] > '9')
            return;
        n = 10 * n + (start[i] - '0');
    }
    *result = n;
}

/* "name=value:name=value". What is not known or makes no sense is ignored */
void
__ubsan_parse_options(struct ubsan_options *options, const char *string) {
    options->halt_on_error = 0;
    options->print_stacktrace = 0;
    options->exitcode = 1;

    if (string == NULL)
        return;

    while (*string != '\0') {
        const char *name = string, *value;
        size_t name_length, length;

        while (*string != '\0' && *string != '=' && !is_separator(*string))
            string++;
        name_length = string - name;
        if (*string != '=') {
            if (*string != '\0')
                string++;
            continue;
        }

        value = ++string;
        while (*string != '\0' && !is_separator(*string))
            string++;
        length = string - value;

        if (is_word(name, name_length, "halt_on_error"))
            parse_bool(value, length, &options->halt_on_error);
        else if (is_word(name, name_length, "print_stacktrace"))
            parse_bool(value, length, &options->print_stacktrace);
        else if (is_word(name, name_length, "exitcode"))
            parse_number(value, length, &options->exitcode);
    }
}

/* Read once, at the first report. Two threads that do it at once find the same */
static const struct ubsan_options *
get_options(void) {
    static struct ubsan_options options;
    static volatile int known;

    if (!known) {
        struct ubsan_options found;

        __ubsan_parse_options(&found, getenv("UBSAN_OPTIONS"));
        options = found;
        __sync_synchronize();
        known = 1;
    }

    return &options;
}

/*
 * A check without a place in the source is known by the address of its call.
 * When the table is full, such a check is reported each time.
 */
static int
is_known_caller(void *caller) {
    static void *volatile callers[64];
    size_t i;

    for (i = 0; i < sizeof(callers) / sizeof(callers[0]); i++) {
        void *old = __sync_val_compare_and_swap(&callers[i], NULL, caller);

        if (old == NULL)
            return 0;
        if (old == caller)
            return 1;
    }

    return 0;
}

/* Sets the column to UBSAN_REPORTED and returns what it was: one thread only gets the real one */
static uint32_t
take_column(struct ubsan_location *location) {
    uint32_t column;

    do
        column = *(volatile uint32_t *) &location->column;
    while (!__sync_bool_compare_and_swap(&location->column, column, UBSAN_REPORTED));

    return column;
}

/*
 * Starts a report with "FILE:LINE:COLUMN: runtime error: ". Returns 0, and
 * nothing is to be printed, if there was one from the same place already. A
 * fatal one is always made, since the program ends with it.
 */
int
__ubsan_begin(struct ubsan_report *report, struct ubsan_location *location, int fatal, void *caller) {
    uint32_t column = 0;
    int known;

    report->saved_errno = errno;
    report->caller = caller;
    report->text.used = 0;

    if (location != NULL && location->file != NULL) {
        column = take_column(location);
        known = column == UBSAN_REPORTED;
    } else {
        known = is_known_caller(caller);
    }

    report->fatal = fatal || get_options()->halt_on_error;
    if (known && !report->fatal) {
        errno = report->saved_errno;
        return 0;
    }

    __ubsan_lock();
    if (location != NULL && location->file != NULL)
        __ubsan_put_location(&report->text, location->file, location->line, column);
    else
        __ubsan_put_address(&report->text, (uintptr_t) caller);
    __ubsan_put(&report->text, ": runtime error: ");

    return 1;
}

void
__ubsan_end(struct ubsan_report *report) {
    const struct ubsan_options *options = get_options();

    if (options->print_stacktrace)
        __ubsan_put_stack(&report->text, report->caller);
    __ubsan_flush(&report->text);
    __ubsan_unlock();

    if (report->fatal)
        _exit(options->exitcode);

    errno = report->saved_errno;
}
