/*
 * $Id: string_chk.c,v 1.0 2026-12-31 12:00:00 clib4devs Exp $
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* mempcpy() */
#endif
#include <string.h>

#include "fortify.h"

void *
__memcpy_chk(void *dest, const void *src, size_t n, size_t room) {
    if (n > room)
        __chk_fail();
    return memcpy(dest, src, n);
}

void *
__memmove_chk(void *dest, const void *src, size_t n, size_t room) {
    if (n > room)
        __chk_fail();
    return memmove(dest, src, n);
}

void *
__mempcpy_chk(void *dest, const void *src, size_t n, size_t room) {
    if (n > room)
        __chk_fail();
    return (char *) memcpy(dest, src, n) + n;
}

void *
__memset_chk(void *dest, int c, size_t n, size_t room) {
    if (n > room)
        __chk_fail();
    return memset(dest, c, n);
}

char *
__stpcpy_chk(char *dest, const char *src, size_t room) {
    size_t length = strlen(src);

    if (length >= room)
        __chk_fail();
    return (char *) memcpy(dest, src, length + 1) + length;
}

char *
__strcpy_chk(char *dest, const char *src, size_t room) {
    __stpcpy_chk(dest, src, room);
    return dest;
}

/* These two always write N characters */
char *
__strncpy_chk(char *dest, const char *src, size_t n, size_t room) {
    if (n > room)
        __chk_fail();
    return strncpy(dest, src, n);
}

char *
__stpncpy_chk(char *dest, const char *src, size_t n, size_t room) {
    if (n > room)
        __chk_fail();
    return stpncpy(dest, src, n);
}

/* Up to LIMIT characters of S, which may have no end there. Any limit will do, also (size_t) -1 */
static size_t
length_within(const char *s, size_t limit) {
    size_t length = 0;

    while (length < limit && s[length] != '\0')
        length++;
    return length;
}

char *
__strncat_chk(char *dest, const char *src, size_t n, size_t room) {
    size_t used = length_within(dest, room), more = length_within(src, n);

    /* USED is all of the room if the string does not end inside of it */
    if (more >= room - used)
        __chk_fail();
    memcpy(dest + used, src, more);
    dest[used + more] = '\0';
    return dest;
}

char *
__strcat_chk(char *dest, const char *src, size_t room) {
    return __strncat_chk(dest, src, (size_t) -1, room);
}
