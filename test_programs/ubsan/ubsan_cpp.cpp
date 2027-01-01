/*
 * -fsanitize=undefined in C++, where it has -fsanitize=vptr too: is there an
 * object of the class at the address? Started with "missing" it runs off the
 * end of a function that has to return a value, with "abort" see below.
 */
#include <new>
#include <stdint.h>

#include "capture.h"

struct Base {
    virtual ~Base() {}
    virtual int get() { return 1; }
    int value;
};

struct Other {
    virtual ~Other() {}
    virtual int other() { return 2; }
    int value;
};

struct Lone {
    virtual ~Lone() {}
    int value;
};

struct Single : Base {};
struct Deep : Single {};

namespace space {
struct Both : Base, Other {
    int more;
};
struct Nested : Both {};
}

struct Virtual : virtual Base {
    int more;
};

template <class T> struct Box : Other {
    T thing;
};

enum Color { RED, GREEN, BLUE };

static volatile int i;

#define ADDRESS_DIGITS (sizeof(void *) == 8 ? 12 : 8)

static const char *
address(const void *p) {
    static char buffers[8][24];
    static int next;
    char *buffer = buffers[next++ % 8];

    sprintf(buffer, "0x%0*lx", ADDRESS_DIGITS, (unsigned long) (uintptr_t) p);
    return buffer;
}

/* The bytes as they have to be shown: from 4 before P, which is a multiple of 8 */
static const char *
shown(const void *p, const char *marks, const char *label) {
    static char buffer[1000];
    const unsigned char *at = (const unsigned char *) p - 4;
    char *out = buffer;
    int k, column = 14;

    for (k = 0; k < 32; k++)
        out += sprintf(out, k % 8 == 4 ? "  %02x" : " %02x", at[k]);
    out += sprintf(out, "\n%14s%s\n", "", marks);
    for (; *marks == ' ' || (marks[0] == '^' && marks[1] == ' '); marks++)
        column++;
    sprintf(out, "%*s%s\n", column, "", label);
    return buffer;
}

static const char *
at_start(void) {
    return sizeof(void *) == 8 ? "^~~~~~~~~~~~~~~~~~~~~~~" : "^~~~~~~~~~~";
}

static int __attribute__((noinline))
member(Base *p) {
    return p->value;
}
enum { MEMBER_LINE = __LINE__ - 2 };

static int __attribute__((noinline))
call(Base *p) {
    return p->get();
}

/* Is what follows the place this text? The checks of one line may make several reports: the first counts */
static void
compare(const char *what, int line, const char *expected) {
    const char *got = capture_end(), *text = skip_location(got, __FILE__, line);
    int ok = text != NULL && strncmp(text, expected, strlen(expected)) == 0;

    check(ok, what);
    if (!ok)
        printf("  expected at line %d: %s\n  got: %s\n", line, expected, got);
}

template <class T> struct Room {
    char before[8];
    T thing;
    char behind[40];
} __attribute__((aligned(16)));

#define WRONG(pointer, kind, class_, ...)                                                                \
    do {                                                                                                 \
        char expected[1500];                                                                             \
        void *volatile hidden = (void *) (pointer);                                                      \
        Base *p = (Base *) hidden;                                                                       \
        const char *const note_of_it = (__VA_ARGS__);                                                    \
        sprintf(expected, kind " address %s which does not point to an object of type '" class_ "'\n%s", \
                address(hidden), note_of_it);                                                            \
        capture_begin();                                                                                 \
        i = p->value;                                                                                    \
        compare(#pointer, __LINE__, expected);                                                           \
    } while (0)

static const char *
note(const void *object, const char *text, const void *from, const char *marks, const char *label) {
    static char buffer[1400];

    sprintf(buffer, "%s: note: object %s\n%s", address(object), text, shown(from, marks, label));
    return buffer;
}

static void
virtual_tables(void) {
    static Room<Lone> lone;
    static Room<space::Both> both;
    static Room<space::Nested> nested;
    static Room<Box<int> > box;
    static Room<void *> nothing, garbage;
    static uintptr_t table[4] __attribute__((aligned(16)));
    struct Local : Other {};
    static Room<Local> local;
    Other *other = &both.thing;
    int offset = (int) ((char *) other - (char *) &both.thing);
    char marks[200], text[200];

    WRONG(&lone.thing, "member access within", "Base", note(&lone.thing, "is of type 'Lone'", &lone.thing, at_start(), "vptr for 'Lone'"));

    /* The second base: what is shown starts with the object, its part is underlined */
    sprintf(marks, "^%*s", sizeof(void *) == 8 ? 49 : 24, "");
    memset(marks + strlen(marks), 0, 1);
    strcat(marks, at_start());
    marks[strlen(marks) - strlen(at_start())] = '~';
    sprintf(text, "is base class subobject at offset %d within object of type 'space::Both'", offset);
    WRONG(other, "member access within", "Base", note(&both.thing, text, &both.thing, marks, "vptr for 'Other' base class of 'space::Both'"));
    sprintf(text, "is base class subobject at offset %d within object of type 'space::Nested'", offset);
    WRONG((Other *) &nested.thing, "member access within", "Base", note(&nested.thing, text, &nested.thing, marks, "vptr for 'Other' base class of 'space::Nested'"));

    WRONG(&box.thing, "member access within", "Base", note(&box.thing, "is of type '3BoxIiE'", &box.thing, at_start(), "vptr for '3BoxIiE'"));
    WRONG(&local.thing, "member access within", "Base", note(&local.thing, "is of type 'ZL14virtual_tablesvE5Local'", &local.thing, at_start(), "vptr for 'ZL14virtual_tablesvE5Local'"));

    WRONG(&nothing.thing, "member access within", "Base", note(&nothing.thing, "has invalid vptr", &nothing.thing, at_start(), "invalid vptr"));
    /* A table without a type_info, and one that says it is not where it can be */
    garbage.thing = &table[2];
    WRONG(&garbage.thing, "member access within", "Base", note(&garbage.thing, "has invalid vptr", &garbage.thing, at_start(), "invalid vptr"));
    table[0] = (uintptr_t) 0 - 0x200000;
    table[1] = ((uintptr_t *) *(void **) &lone.thing)[-1];
    WRONG(&garbage.thing, "member access within", "Base", note(&garbage.thing, "has invalid vptr", &garbage.thing, at_start(), "invalid vptr"));
    table[0] = 8;
    WRONG(&garbage.thing, "member access within", "Base", note(&garbage.thing, "has invalid vptr", &garbage.thing, at_start(), "invalid vptr"));
}

static void
right_objects(void) {
    static Base base;
    static Single single;
    static Deep deep;
    static space::Both both;
    static space::Nested nested;
    static Virtual with_virtual;
    Base *const all[] = {&base, &single, &deep, &both, &nested, &with_virtual};
    size_t k;

    capture_begin();
    for (k = 0; k < sizeof(all) / sizeof(all[0]); k++) {
        i = member(all[k]);
        i = call(all[k]);
    }
    for (k = 0; k < sizeof(all) / sizeof(all[0]); k++)
        i = member(all[k]);
    i = ((Other *) &nested)->other();
    i = static_cast<space::Both *>((Other *) &both)->more;
    expect_nothing("objects of the class and of those made from it");
}

/* A type_info of a sort that this file does not know, as from another libstdc++ */
static void
foreign_type(void) {
    static uintptr_t unknown_sort[4] = {0, 0, 1, 1};
    static uintptr_t info[2], garbage[2], table[4], second_table[4];
    static Room<void *> object;

    info[0] = (uintptr_t) &unknown_sort[2];
    info[1] = (uintptr_t) "7Foreign";
    table[1] = (uintptr_t) info;
    object.thing = &table[2];
    capture_begin();
    i = member((Base *) &object.thing);
    expect_nothing("a class that cannot be looked into is not reported");

    /* What was right once is remembered by its table, so this needs another */
    garbage[0] = info[0];
    garbage[1] = (uintptr_t) "no name of a class";
    second_table[1] = (uintptr_t) garbage;
    object.thing = &second_table[2];
    WRONG(&object.thing, "member access within", "Base", note(&object.thing, "has invalid vptr", &object.thing, at_start(), "invalid vptr"));
}

/* The handler itself, with type_infos made by hand */
struct by_hand {
    const char *file;
    uint32_t line;
    uint32_t column;
    const void *type;
    const void *type_info;
    unsigned char kind;
};
/* By another name, for GCC knows this one with arguments of its own */
extern "C" void cache_miss(struct by_hand *data, uintptr_t pointer, uintptr_t hash) __asm__("__ubsan_handle_dynamic_type_cache_miss");
extern "C" uintptr_t __ubsan_vptr_type_cache[128];

static void
local_names(void) {
    static Lone lone;
    static const struct { uint16_t kind, info; char name[8]; } type = {0xffff, 0, "'Same'"};
    static uintptr_t one[2], other[2], table[4];
    static void *object;
    static struct by_hand data = {"hand.cpp", 1, 1, &type, one, 3};
    static struct by_hand data_other = {"hand.cpp", 2, 1, &type, other, 3};

    /* Two classes of one name that only their own file can see; the sort of both is that of Lone */
    one[0] = other[0] = **(uintptr_t **) (*(uintptr_t **) &lone - 1);
    one[1] = (uintptr_t) "*4Same";
    other[1] = (uintptr_t) strcpy((char *) malloc(10), "*4Same"); /* another place: names are compared by it first */
    table[1] = (uintptr_t) one;
    object = &table[2];

    capture_begin();
    cache_miss(&data, (uintptr_t) &object, 1000);
    expect_nothing("the class itself");
    check(__ubsan_vptr_type_cache[1000 % 128] == 1000, "what is right is remembered");
    capture_begin();
    cache_miss(&data_other, (uintptr_t) &object, 1001);
    capture_end();
    check(strncmp(captured, "hand.cpp:2:1: runtime error: member access within address ", 57) == 0 && strstr(captured, "is of type '4Same'") == NULL && strstr(captured, "is of type 'Same'") != NULL,
          "another class of the same name in another file");
    check(__ubsan_vptr_type_cache[1001 % 128] != 1001, "what is wrong is not remembered");
}

static void
others(void) {
    static Lone lone;
    Base *volatile null_base = NULL;
    int *volatile null_int = NULL;
    void *volatile hidden = &lone;
    unsigned char raw = 7;
    bool *volatile truth = (bool *) &raw;
    char expected[300];

    REPORTS(int &r = *null_int; i = &r != NULL, "reference binding to null pointer of type 'int'\n");
    (void) null_base;

    /* A cast down to a class that the object is not of */
    capture_begin();
    null_base = static_cast<Base *>((Base *) hidden);
    null_base = static_cast<Single *>((Base *) hidden);
    sprintf(expected, "downcast of address %s which does not point to an object of type 'Single'\n%s: note: object is of type 'Lone'\n", address(hidden), address(hidden));
    compare("static_cast", __LINE__ - 2, expected);

    REPORTS(i = *truth, "load of value 7, which is not a valid value for type 'bool'\n");
}

static int __attribute__((noinline))
missing_return(int x) {
    if (x > 1)
        return 1;
}
enum { MISSING_LINE = __LINE__ - 4 };

#define CHILD_FILE "ubsan_child.tmp"

int
main(int argc, char **argv) {
    char command[1000];
    const char *text;
    int status;

    if (argc > 1) {
        int fd = open(CHILD_FILE, O_RDWR | O_CREAT | O_TRUNC, 0644);

        dup2(fd, 2);
        return missing_return(argc - 2) + 42;
    }

    virtual_tables();
    right_objects();
    foreign_type();
    local_names();
    others();

    fflush(stdout);
    sprintf(command, "%s missing", argv[0]);
    status = system(command);
#ifndef __amigaos4__
    status = status >> 8 & 255;
#endif
    check(status == 1, "a missing return ends the program");
    text = skip_location(read_captured(CHILD_FILE), __FILE__, MISSING_LINE);
    check(text != NULL && strcmp(text, "execution reached the end of a value-returning function without returning a value\n") == 0, "a missing return: the report");
    if (text == NULL)
        printf("  got %s\n", captured);
    remove(CHILD_FILE);

    return result();
}
