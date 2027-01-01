/*
 * $Id: ubsan_vptr.c,v 1.0 2026-12-31 12:00:00 clib4devs Exp $
 *
 * -fsanitize=vptr, a part of -fsanitize=undefined in C++: is there an object
 * of the class at the address? The virtual table of an object names its
 * class, and the type_info of a class names its bases (Itanium C++ ABI,
 * which GCC uses on all targets), so this needs nothing of libstdc++: the
 * virtual tables of the three sorts of type_info are in the program if it
 * has such a class.
 */
#include <string.h>

#include "ubsan_internal.h"

#define CACHE_SIZE 128

/* The checks look here first and call only if their hash is not in its place */
extern uintptr_t __ubsan_vptr_type_cache[CACHE_SIZE];
uintptr_t __ubsan_vptr_type_cache[CACHE_SIZE];

struct class_info {
    const uintptr_t *vtable;
    const char *name;
};

struct class_info_single { /* one base at offset 0 */
    struct class_info info;
    const struct class_info *base;
};

struct class_info_many {
    struct class_info info;
    unsigned flags;
    unsigned count;
    struct {
        const struct class_info *base;
        long offset; /* the lower 8 bits are flags */
    } bases[1];
};

#define BASE_IS_VIRTUAL 1

extern const uintptr_t _ZTVN10__cxxabiv117__class_type_infoE[] __attribute__((weak));
extern const uintptr_t _ZTVN10__cxxabiv120__si_class_type_infoE[] __attribute__((weak));
extern const uintptr_t _ZTVN10__cxxabiv121__vmi_class_type_infoE[] __attribute__((weak));

/* With -fPIC the GCC for AmigaOS forgets that they are weak */
#ifdef __ELF__
__asm__(".weak _ZTVN10__cxxabiv117__class_type_infoE\n\t"
        ".weak _ZTVN10__cxxabiv120__si_class_type_infoE\n\t"
        ".weak _ZTVN10__cxxabiv121__vmi_class_type_infoE");
#endif

/* An object points behind the two first words of its virtual table */
#define IS_A(class, table) ((table) != NULL && (class)->vtable == (table) + 2)
#define HAS_NO_BASE(class) IS_A(class, _ZTVN10__cxxabiv117__class_type_infoE)
#define HAS_ONE_BASE(class) IS_A(class, _ZTVN10__cxxabiv120__si_class_type_infoE)
#define HAS_MANY_BASES(class) IS_A(class, _ZTVN10__cxxabiv121__vmi_class_type_infoE)

/* No object is larger than that: what says so is not a virtual table */
#define MAX_OFFSET (1 << 20)

static int
is_same(const struct class_info *a, const struct class_info *b) {
    /* A name with '*' is of a class that no other file can see */
    return a == b || a->name == b->name || (a->name[0] != '*' && strcmp(a->name, b->name) == 0);
}

/* Is there a BASE at OFFSET in a CLASS? */
static int
contains(const struct class_info *class, const struct class_info *base, intptr_t offset) {
    while (!is_same(class, base)) {
        if (HAS_MANY_BASES(class)) {
            const struct class_info_many *many = (const struct class_info_many *) class;
            unsigned i;

            for (i = 0; i < many->count; i++) {
                /* Where a virtual base is depends on the object: taken as right */
                if ((many->bases[i].offset & BASE_IS_VIRTUAL) != 0)
                    return 1;
                if (contains(many->bases[i].base, base, offset - (many->bases[i].offset >> 8)))
                    return 1;
            }
            return 0;
        }

        if (!HAS_ONE_BASE(class))
            return 0;
        class = ((const struct class_info_single *) class)->base;
    }

    return offset == 0;
}

/* The class of the part of a CLASS that is at OFFSET and has the virtual table there, or NULL */
static const struct class_info *
find_part(const struct class_info *class, intptr_t offset) {
    while (offset != 0) {
        if (HAS_MANY_BASES(class)) {
            const struct class_info_many *many = (const struct class_info_many *) class;
            const struct class_info *best = NULL;
            intptr_t at = -1;
            unsigned i;

            /* The last base that starts at or before the offset */
            for (i = 0; i < many->count; i++) {
                intptr_t start = many->bases[i].offset >> 8;

                if ((many->bases[i].offset & BASE_IS_VIRTUAL) == 0 && start <= offset && start > at) {
                    best = many->bases[i].base;
                    at = start;
                }
            }
            if (best == NULL)
                return NULL;
            class = best;
            offset -= at;
        } else if (HAS_ONE_BASE(class)) {
            class = ((const struct class_info_single *) class)->base;
        } else {
            return NULL;
        }
    }

    return class;
}

/*
 * A shared object may have a libstdc++ of its own, and then its type_infos
 * are of sorts unknown here. What they say is not looked at, but the name
 * tells them from garbage: a mangled one starts with a digit, N, S, Z or '*'.
 */
static int
is_foreign(const struct class_info *class) {
    char c = class->name[0];

    return !HAS_NO_BASE(class) && !HAS_ONE_BASE(class) && !HAS_MANY_BASES(class) && ((c >= '1' && c <= '9') || c == 'N' || c == 'S' || c == 'Z' || c == '*');
}

/*
 * The class an object was made as, and where in it the address is. NULL if
 * there is no virtual table, or not one of a class.
 */
static const struct class_info *
get_class(uintptr_t pointer, intptr_t *offset) {
    const struct class_info *class;
    const intptr_t *vtable;

    if (pointer % sizeof(uintptr_t) != 0 || !__ubsan_readable(pointer, sizeof(uintptr_t)))
        return NULL;

    vtable = *(const intptr_t *const *) pointer;
    if ((uintptr_t) vtable % sizeof(uintptr_t) != 0 || (uintptr_t) vtable < 2 * sizeof(uintptr_t) || !__ubsan_readable((uintptr_t) (vtable - 2), 2 * sizeof(uintptr_t)))
        return NULL;

    *offset = -vtable[-2];
    if (*offset < 0 || *offset > MAX_OFFSET)
        return NULL;

    class = (const struct class_info *) vtable[-1];
    if ((uintptr_t) class % sizeof(uintptr_t) != 0 || !__ubsan_readable((uintptr_t) class, sizeof(*class)))
        return NULL;

    if (!__ubsan_readable((uintptr_t) class->name, 1) || (uintptr_t) class->vtable % sizeof(uintptr_t) != 0 || !__ubsan_readable((uintptr_t) class->vtable, sizeof(uintptr_t)))
        return NULL;

    return class;
}

/*
 * The name of a class in readable form, with quotes. "3Foo" and "N2ns3FooE"
 * are all there is but for templates, local classes and the like: those are
 * printed as the compiler writes them, c++filt -t makes them readable.
 */
static void
put_class(struct ubsan_text *text, const struct class_info *class) {
    const char *name = class->name + (class->name[0] == '*');
    int print;

    __ubsan_put(text, "'");
    for (print = 0; print <= 1; print++) { /* look first whether it is so */
        const char *p = name + (name[0] == 'N');
        int parts = 0;

        while (*p >= '1' && *p <= '9') {
            size_t length = 0;
            char c[2] = {0, 0};

            while (*p >= '0' && *p <= '9' && length < 10000)
                length = 10 * length + (size_t) (*p++ - '0');
            if (print && parts > 0)
                __ubsan_put(text, "::");
            for (; length > 0 && *p != '\0'; length--) {
                c[0] = *p++;
                if (print)
                    __ubsan_put(text, c);
            }
            if (length > 0)
                break;
            parts++;
        }

        if (parts == 0 || strcmp(p, name[0] == 'N' ? "E" : "") != 0) {
            __ubsan_put(text, name);
            break;
        }
    }
    __ubsan_put(text, "'");
}

/****************************************************************************/

struct vptr_data {
    struct ubsan_location location;
    const struct ubsan_type *type;
    const struct class_info *class;
    unsigned char kind;
};

static void
handle_dynamic_type_cache_miss(struct vptr_data *data, uintptr_t pointer, uintptr_t hash, int fatal, void *caller) {
    struct ubsan_report report;
    struct ubsan_text *text = &report.text;
    const struct class_info *class, *part;
    intptr_t offset = 0;
    int column;

    class = get_class(pointer, &offset);
    if (class != NULL) {
        if (contains(class, data->class, offset) || is_foreign(class)) {
            __ubsan_vptr_type_cache[hash % CACHE_SIZE] = hash;
            return;
        }
        if (!HAS_NO_BASE(class) && !HAS_ONE_BASE(class) && !HAS_MANY_BASES(class))
            class = NULL;
    }

    if (!__ubsan_begin(&report, &data->location, fatal, caller))
        return;

    __ubsan_put(text, __ubsan_access_name(data->kind));
    __ubsan_put(text, " address ");
    __ubsan_put_address(text, pointer);
    __ubsan_put(text, " which does not point to an object of type ");
    __ubsan_put(text, data->type->name);
    __ubsan_put(text, "\n");

    if (class == NULL)
        offset = 0;
    __ubsan_put_address(text, pointer - (uintptr_t) offset);
    if (class == NULL) {
        __ubsan_put(text, ": note: object has invalid vptr\n");
    } else {
        if (offset == 0) {
            __ubsan_put(text, ": note: object is of type ");
        } else {
            __ubsan_put(text, ": note: object is base class subobject at offset ");
            __ubsan_put_unsigned(text, (uint64_t) offset);
            __ubsan_put(text, " within object of type ");
        }
        put_class(text, class);
        __ubsan_put(text, "\n");
    }

    column = __ubsan_put_memory(text, pointer - (uintptr_t) offset, pointer, sizeof(uintptr_t));
    if (column >= 0) {
        while (column-- > 0)
            __ubsan_put(text, " ");
        if (class == NULL) {
            __ubsan_put(text, "invalid vptr");
        } else {
            part = find_part(class, offset);
            __ubsan_put(text, "vptr for ");
            put_class(text, part != NULL ? part : class);
            if (part != NULL && offset != 0) {
                __ubsan_put(text, " base class of ");
                put_class(text, class);
            }
        }
        __ubsan_put(text, "\n");
    }

    __ubsan_end(&report);
}

HANDLER(dynamic_type_cache_miss, (struct vptr_data *data, uintptr_t pointer, uintptr_t hash), (data, pointer, hash, fatal, caller))
