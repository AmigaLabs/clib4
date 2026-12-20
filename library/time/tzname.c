/*
 * $Id: time_tzname.c,v 1.0 2026-12-20 12:00:00 clib4devs Exp $
*/

#include <time.h>

/*
 * POSIX tzname[]: the names of the standard and the summer time zone. The
 * array is linked into each program from libc, as data cannot be reached
 * through the library's interface. Its two pointers are taken from the
 * library when the program starts. They point to buffers that the library
 * keeps for the life of the program and that tzset() rewrites in place, so
 * the names they point to stay current.
 */
char *tzname[2];

static void __attribute__((constructor, used))
__tzname_init(void) {
    char **names = __get_tzname();

    tzname[0] = names[0];
    tzname[1] = names[1];
}
