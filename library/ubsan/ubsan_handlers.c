/*
 * $Id: ubsan_handlers.c,v 1.0 2026-12-31 12:00:00 clib4devs Exp $
 *
 * The functions which GCC 6 to 15 call where a check of -fsanitize=undefined
 * fails, except for the one of -fsanitize=vptr (ubsan_vptr.c).
 */
#include "ubsan_internal.h"

const char *
__ubsan_access_name(unsigned kind) {
    static const char *const names[] = {
        "load of", "store to", "reference binding to", "member access within", "member call on",
        "constructor call on", "downcast of", "downcast of", "upcast of", "cast to virtual base of"
    };

    return kind < sizeof(names) / sizeof(names[0]) ? names[kind] : "access to";
}

/****************************************************************************/

/* A null pointer, one that is not aligned, or one to an object that is too small */
static void
report_access(struct ubsan_location *location, const struct ubsan_type *type, uintptr_t alignment, unsigned kind, uintptr_t pointer, int fatal, void *caller) {
    struct ubsan_report report;
    struct ubsan_text *text = &report.text;

    if (!__ubsan_begin(&report, location, fatal, caller))
        return;

    __ubsan_put(text, __ubsan_access_name(kind));
    if (pointer == 0) {
        __ubsan_put(text, " null pointer of type ");
        __ubsan_put(text, type->name);
    } else if (alignment != 0 && (pointer & (alignment - 1)) != 0) {
        __ubsan_put(text, " misaligned address ");
        __ubsan_put_address(text, pointer);
        __ubsan_put(text, " for type ");
        __ubsan_put(text, type->name);
        __ubsan_put(text, ", which requires ");
        __ubsan_put_unsigned(text, alignment);
        __ubsan_put(text, " byte alignment");
    } else {
        __ubsan_put(text, " address ");
        __ubsan_put_address(text, pointer);
        __ubsan_put(text, " with insufficient space for an object of type ");
        __ubsan_put(text, type->name);
    }
    __ubsan_put(text, "\n");

    if (pointer != 0) {
        __ubsan_put_address(text, pointer);
        __ubsan_put(text, ": note: pointer points here\n");
        __ubsan_put_memory(text, pointer, 0, 0);
    }

    __ubsan_end(&report);
}

/* Up to GCC 7 */
struct type_mismatch_data {
    struct ubsan_location location;
    const struct ubsan_type *type;
    unsigned long alignment;
    unsigned char kind;
};

static void
handle_type_mismatch(struct type_mismatch_data *data, uintptr_t pointer, int fatal, void *caller) {
    report_access(&data->location, data->type, data->alignment, data->kind, pointer, fatal, caller);
}

HANDLER(type_mismatch, (struct type_mismatch_data *data, uintptr_t pointer), (data, pointer, fatal, caller))

/* From GCC 8 on */
struct type_mismatch_data_v1 {
    struct ubsan_location location;
    const struct ubsan_type *type;
    unsigned char log_alignment;
    unsigned char kind;
};

static void
handle_type_mismatch_v1(struct type_mismatch_data_v1 *data, uintptr_t pointer, int fatal, void *caller) {
    uintptr_t alignment = data->log_alignment < 8 * sizeof(uintptr_t) ? (uintptr_t) 1 << data->log_alignment : 0;

    report_access(&data->location, data->type, alignment, data->kind, pointer, fatal, caller);
}

HANDLER(type_mismatch_v1, (struct type_mismatch_data_v1 *data, uintptr_t pointer), (data, pointer, fatal, caller))

/****************************************************************************/

/* Of overflow, division and negation, and of a load */
struct typed_data {
    struct ubsan_location location;
    const struct ubsan_type *type;
};

static void
report_overflow(struct typed_data *data, ubsan_value left, const char *operator, ubsan_value right, int fatal, void *caller) {
    struct ubsan_report report;
    struct ubsan_text *text = &report.text;

    if (!__ubsan_begin(&report, &data->location, fatal, caller))
        return;

    __ubsan_put(text, (data->type->info & 1) != 0 ? "signed" : "unsigned");
    __ubsan_put(text, " integer overflow: ");
    __ubsan_put_value(text, data->type, left);
    __ubsan_put(text, operator);
    __ubsan_put_value(text, data->type, right);
    __ubsan_put(text, " cannot be represented in type ");
    __ubsan_put(text, data->type->name);
    __ubsan_put(text, "\n");
    __ubsan_end(&report);
}

#define handle_add_overflow(data, left, right, fatal, caller) report_overflow(data, left, " + ", right, fatal, caller)
#define handle_sub_overflow(data, left, right, fatal, caller) report_overflow(data, left, " - ", right, fatal, caller)
#define handle_mul_overflow(data, left, right, fatal, caller) report_overflow(data, left, " * ", right, fatal, caller)

HANDLER(add_overflow, (struct typed_data *data, ubsan_value left, ubsan_value right), (data, left, right, fatal, caller))
HANDLER(sub_overflow, (struct typed_data *data, ubsan_value left, ubsan_value right), (data, left, right, fatal, caller))
HANDLER(mul_overflow, (struct typed_data *data, ubsan_value left, ubsan_value right), (data, left, right, fatal, caller))

static void
handle_negate_overflow(struct typed_data *data, ubsan_value value, int fatal, void *caller) {
    struct ubsan_report report;
    struct ubsan_text *text = &report.text;

    if (!__ubsan_begin(&report, &data->location, fatal, caller))
        return;

    __ubsan_put(text, "negation of ");
    __ubsan_put_value(text, data->type, value);
    __ubsan_put(text, " cannot be represented in type ");
    __ubsan_put(text, data->type->name);
    if ((data->type->info & 1) != 0)
        __ubsan_put(text, "; cast to an unsigned type to negate this value to itself");
    __ubsan_put(text, "\n");
    __ubsan_end(&report);
}

HANDLER(negate_overflow, (struct typed_data *data, ubsan_value value), (data, value, fatal, caller))

static void
handle_divrem_overflow(struct typed_data *data, ubsan_value left, ubsan_value right, int fatal, void *caller) {
    struct ubsan_report report;
    struct ubsan_text *text = &report.text;
    struct ubsan_integer divisor;

    if (!__ubsan_begin(&report, &data->location, fatal, caller))
        return;

    /* Of floating point numbers only the division by zero is checked */
    if (__ubsan_get_integer(data->type, right, &divisor) && divisor.negative && divisor.low == ~(uint64_t) 0 && divisor.high == ~(uint64_t) 0) {
        __ubsan_put(text, "division of ");
        __ubsan_put_value(text, data->type, left);
        __ubsan_put(text, " by -1 cannot be represented in type ");
        __ubsan_put(text, data->type->name);
    } else {
        __ubsan_put(text, "division by zero");
    }
    __ubsan_put(text, "\n");
    __ubsan_end(&report);
}

HANDLER(divrem_overflow, (struct typed_data *data, ubsan_value left, ubsan_value right), (data, left, right, fatal, caller))

static void
handle_load_invalid_value(struct typed_data *data, ubsan_value value, int fatal, void *caller) {
    struct ubsan_report report;
    struct ubsan_text *text = &report.text;

    if (!__ubsan_begin(&report, &data->location, fatal, caller))
        return;

    __ubsan_put(text, "load of value ");
    __ubsan_put_value(text, data->type, value);
    __ubsan_put(text, ", which is not a valid value for type ");
    __ubsan_put(text, data->type->name);
    __ubsan_put(text, "\n");
    __ubsan_end(&report);
}

HANDLER(load_invalid_value, (struct typed_data *data, ubsan_value value), (data, value, fatal, caller))

static void
handle_vla_bound_not_positive(struct typed_data *data, ubsan_value bound, int fatal, void *caller) {
    struct ubsan_report report;
    struct ubsan_text *text = &report.text;

    if (!__ubsan_begin(&report, &data->location, fatal, caller))
        return;

    __ubsan_put(text, "variable length array bound evaluates to non-positive value ");
    __ubsan_put_value(text, data->type, bound);
    __ubsan_put(text, "\n");
    __ubsan_end(&report);
}

HANDLER(vla_bound_not_positive, (struct typed_data *data, ubsan_value bound), (data, bound, fatal, caller))

/****************************************************************************/

/* The left and the right operand, the array and the index, or from and to */
struct two_types_data {
    struct ubsan_location location;
    const struct ubsan_type *first;
    const struct ubsan_type *second;
};

static void
handle_shift_out_of_bounds(struct two_types_data *data, ubsan_value left, ubsan_value right, int fatal, void *caller) {
    struct ubsan_report report;
    struct ubsan_text *text = &report.text;
    struct ubsan_integer value = {0, 0, 0}, places = {0, 0, 0};
    unsigned width = 1U << ((data->first->info >> 1) & 15);

    if (!__ubsan_begin(&report, &data->location, fatal, caller))
        return;

    __ubsan_get_integer(data->first, left, &value);
    __ubsan_get_integer(data->second, right, &places);

    if (places.negative) {
        __ubsan_put(text, "shift exponent ");
        __ubsan_put_value(text, data->second, right);
        __ubsan_put(text, " is negative");
    } else if (places.high != 0 || places.low >= width) {
        __ubsan_put(text, "shift exponent ");
        __ubsan_put_value(text, data->second, right);
        __ubsan_put(text, " is too large for ");
        __ubsan_put_unsigned(text, width);
        __ubsan_put(text, "-bit type ");
        __ubsan_put(text, data->first->name);
    } else if (value.negative) {
        __ubsan_put(text, "left shift of negative value ");
        __ubsan_put_value(text, data->first, left);
    } else {
        __ubsan_put(text, "left shift of ");
        __ubsan_put_value(text, data->first, left);
        __ubsan_put(text, " by ");
        __ubsan_put_value(text, data->second, right);
        __ubsan_put(text, " places cannot be represented in type ");
        __ubsan_put(text, data->first->name);
    }
    __ubsan_put(text, "\n");
    __ubsan_end(&report);
}

HANDLER(shift_out_of_bounds, (struct two_types_data *data, ubsan_value left, ubsan_value right), (data, left, right, fatal, caller))

static void
handle_out_of_bounds(struct two_types_data *data, ubsan_value index, int fatal, void *caller) {
    struct ubsan_report report;
    struct ubsan_text *text = &report.text;

    if (!__ubsan_begin(&report, &data->location, fatal, caller))
        return;

    __ubsan_put(text, "index ");
    __ubsan_put_value(text, data->second, index);
    __ubsan_put(text, " out of bounds for type ");
    __ubsan_put(text, data->first->name);
    __ubsan_put(text, "\n");
    __ubsan_end(&report);
}

HANDLER(out_of_bounds, (struct two_types_data *data, ubsan_value index), (data, index, fatal, caller))

static void
handle_float_cast_overflow(struct two_types_data *data, ubsan_value value, int fatal, void *caller) {
    struct ubsan_report report;
    struct ubsan_text *text = &report.text;

    if (!__ubsan_begin(&report, &data->location, fatal, caller))
        return;

    __ubsan_put_value(text, data->first, value);
    __ubsan_put(text, " is outside the range of representable values of type ");
    __ubsan_put(text, data->second->name);
    __ubsan_put(text, "\n");
    __ubsan_end(&report);
}

HANDLER(float_cast_overflow, (struct two_types_data *data, ubsan_value value), (data, value, fatal, caller))

/****************************************************************************/

/* The place of the attribute is empty with every GCC so far */
static void
put_attribute(struct ubsan_text *text, const struct ubsan_location *location, const char *name) {
    if (location->file != NULL) {
        __ubsan_put_location(text, location->file, location->line, location->column);
        __ubsan_put(text, ": note: ");
        __ubsan_put(text, name);
        __ubsan_put(text, " attribute specified here\n");
    }
}

struct nonnull_arg_data {
    struct ubsan_location location;
    struct ubsan_location attribute;
    int argument;
};

static void
handle_nonnull_arg(struct nonnull_arg_data *data, int fatal, void *caller) {
    struct ubsan_report report;
    struct ubsan_text *text = &report.text;

    if (!__ubsan_begin(&report, &data->location, fatal, caller))
        return;

    __ubsan_put(text, "null pointer passed as argument ");
    __ubsan_put_unsigned(text, (unsigned) data->argument);
    __ubsan_put(text, ", which is declared to never be null\n");
    put_attribute(text, &data->attribute, "nonnull");
    __ubsan_end(&report);
}

HANDLER(nonnull_arg, (struct nonnull_arg_data *data), (data, fatal, caller))

static void
report_null_return(struct ubsan_location *location, const struct ubsan_location *attribute, int fatal, void *caller) {
    struct ubsan_report report;
    struct ubsan_text *text = &report.text;

    if (!__ubsan_begin(&report, location, fatal, caller))
        return;

    __ubsan_put(text, "null pointer returned from function declared to never return null\n");
    put_attribute(text, attribute, "returns_nonnull");
    __ubsan_end(&report);
}

/* Up to GCC 7 */
struct nonnull_return_data {
    struct ubsan_location location;
    struct ubsan_location attribute;
};

#define handle_nonnull_return(data, fatal, caller) report_null_return(&(data)->location, &(data)->attribute, fatal, caller)

HANDLER(nonnull_return, (struct nonnull_return_data *data), (data, fatal, caller))

/* From GCC 8 on */
#define handle_nonnull_return_v1(attribute, location, fatal, caller) report_null_return(location, attribute, fatal, caller)

HANDLER(nonnull_return_v1, (struct ubsan_location *attribute, struct ubsan_location *location), (attribute, location, fatal, caller))

/****************************************************************************/

/* From GCC 8 on */
static void
handle_pointer_overflow(struct ubsan_location *location, uintptr_t base, uintptr_t result, int fatal, void *caller) {
    struct ubsan_report report;
    struct ubsan_text *text = &report.text;

    if (!__ubsan_begin(&report, location, fatal, caller))
        return;

    if (base == 0 && result == 0) {
        __ubsan_put(text, "applying zero offset to null pointer");
    } else if (base == 0) {
        __ubsan_put(text, "applying non-zero offset ");
        __ubsan_put_unsigned(text, result);
        __ubsan_put(text, " to null pointer");
    } else if (result == 0) {
        __ubsan_put(text, "applying non-zero offset to non-null pointer ");
        __ubsan_put_address(text, base);
        __ubsan_put(text, " produced null pointer");
    } else {
        if ((intptr_t) (base ^ result) < 0)
            __ubsan_put(text, "pointer index expression with base ");
        else if (base > result)
            __ubsan_put(text, "addition of unsigned offset to ");
        else
            __ubsan_put(text, "subtraction of unsigned offset from ");
        __ubsan_put_address(text, base);
        __ubsan_put(text, " overflowed to ");
        __ubsan_put_address(text, result);
    }
    __ubsan_put(text, "\n");
    __ubsan_end(&report);
}

HANDLER(pointer_overflow, (struct ubsan_location *location, uintptr_t base, uintptr_t result), (location, base, result, fatal, caller))

/* From GCC 8 on */
struct invalid_builtin_data {
    struct ubsan_location location;
    unsigned char kind;
};

static void
handle_invalid_builtin(struct invalid_builtin_data *data, int fatal, void *caller) {
    struct ubsan_report report;
    struct ubsan_text *text = &report.text;

    if (!__ubsan_begin(&report, &data->location, fatal, caller))
        return;

    __ubsan_put(text, "passing zero to ");
    __ubsan_put(text, data->kind == 0 ? "__builtin_ctz()" : "__builtin_clz()");
    __ubsan_put(text, ", which is not a valid argument\n");
    __ubsan_end(&report);
}

HANDLER(invalid_builtin, (struct invalid_builtin_data *data), (data, fatal, caller))

/****************************************************************************/

/* After these two the program cannot go on, so they have no second form */
extern void __ubsan_handle_builtin_unreachable(struct ubsan_location *location) __attribute__((noreturn));
extern void __ubsan_handle_missing_return(struct ubsan_location *location) __attribute__((noreturn));

static void __attribute__((noreturn))
report_and_exit(struct ubsan_location *location, const char *what, void *caller) {
    struct ubsan_report report;

    if (__ubsan_begin(&report, location, 1, caller)) {
        __ubsan_put(&report.text, what);
        __ubsan_end(&report);
    }
    __builtin_trap();
}

void
__ubsan_handle_builtin_unreachable(struct ubsan_location *location) {
    report_and_exit(location, "execution reached an unreachable program point\n", __builtin_return_address(0));
}

void
__ubsan_handle_missing_return(struct ubsan_location *location) {
    report_and_exit(location, "execution reached the end of a value-returning function without returning a value\n", __builtin_return_address(0));
}
