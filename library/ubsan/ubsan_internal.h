/*
 * $Id: ubsan_internal.h,v 1.0 2026-12-31 12:00:00 clib4devs Exp $
 *
 * What the files of libubsan share: the data GCC puts beside each check of
 * -fsanitize=undefined, and the report that is made from it.
 *
 * Everything but ubsan_system.c is plain C and runs on any host.
 */
#ifndef _UBSAN_INTERNAL_H
#define _UBSAN_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

/* A value as GCC passes it: itself if it fits into a pointer, else its address */
typedef uintptr_t ubsan_value;

/* The place in the source. Once it is reported the column is set to UBSAN_REPORTED */
struct ubsan_location {
    const char *file;
    uint32_t line;
    uint32_t column;
};

#define UBSAN_REPORTED UINT32_MAX

enum ubsan_kind {
    UBSAN_INTEGER = 0, /* info: bit 0 is set if signed, the rest is log2 of the width in bits */
    UBSAN_FLOAT = 1,   /* info: the width in bits */
    UBSAN_OTHER = 0xffff
};

struct ubsan_type {
    uint16_t kind;
    uint16_t info;
    char name[1]; /* with its quotes, as long as it is */
};

/* An integer of up to 128 bits. A negative one is sign-extended to all of them */
struct ubsan_integer {
    uint64_t high;
    uint64_t low;
    int negative;
};

/* Collects the text of a report and writes it in pieces, so its length has no limit */
struct ubsan_text {
    size_t used;
    char buffer[256];
};

struct ubsan_report {
    struct ubsan_text text;
    void *caller;
    int fatal;
    int saved_errno;
};

/* ubsan_format.c */
extern void __ubsan_flush(struct ubsan_text *text);
extern void __ubsan_put(struct ubsan_text *text, const char *string);
extern void __ubsan_put_unsigned(struct ubsan_text *text, uint64_t value);
extern void __ubsan_put_address(struct ubsan_text *text, uintptr_t address);
extern void __ubsan_put_float(struct ubsan_text *text, long double value);
extern void __ubsan_put_value(struct ubsan_text *text, const struct ubsan_type *type, ubsan_value value);
extern void __ubsan_put_location(struct ubsan_text *text, const char *file, uint32_t line, uint32_t column);
extern int __ubsan_put_memory(struct ubsan_text *text, uintptr_t address, uintptr_t start, size_t length);
extern int __ubsan_get_integer(const struct ubsan_type *type, ubsan_value value, struct ubsan_integer *result);

/* ubsan_report.c */
struct ubsan_options {
    int halt_on_error;
    int print_stacktrace;
    int exitcode;
};

extern void __ubsan_parse_options(struct ubsan_options *options, const char *string);
extern int __ubsan_begin(struct ubsan_report *report, struct ubsan_location *location, int fatal, void *caller);
extern void __ubsan_end(struct ubsan_report *report);

/*
 * Defines the two functions GCC calls for a check on top of handle_NAME.
 * The one with _abort is for -fno-sanitize-recover and does not return.
 */
#define HANDLER(name, parameters, arguments)              \
    extern void __ubsan_handle_##name parameters;         \
    extern void __ubsan_handle_##name##_abort parameters; \
    void __ubsan_handle_##name parameters {               \
        const int fatal = 0;                              \
        void *caller = __builtin_return_address(0);       \
        handle_##name arguments;                          \
    }                                                     \
    void __ubsan_handle_##name##_abort parameters {       \
        const int fatal = 1;                              \
        void *caller = __builtin_return_address(0);       \
        handle_##name arguments;                          \
    }

/* ubsan_handlers.c */
extern const char *__ubsan_access_name(unsigned kind);

/* ubsan_system.c */
extern void __ubsan_write(const char *data, size_t length);
extern int __ubsan_readable(uintptr_t address, size_t length);
extern void __ubsan_put_stack(struct ubsan_text *text, void *caller);
extern void __ubsan_lock(void);
extern void __ubsan_unlock(void);

#endif /* _UBSAN_INTERNAL_H */
