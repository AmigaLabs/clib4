/*
 * $Id: stdio_chk.c,v 1.0 2026-12-31 12:00:00 clib4devs Exp $
 *
 * FLAG asks the GNU C library to refuse %n in a format that can be written
 * to. That is not done here: %n works as it always does.
 */
#include <limits.h>
#include <stdio.h>
#include <unistd.h>

#include "fortify.h"

int
__vsnprintf_chk(char *s, size_t n, int flag, size_t room, const char *format, va_list arg) {
    (void) flag;

    if (n > room)
        __chk_fail();
    return vsnprintf(s, n, format, arg);
}

int
__snprintf_chk(char *s, size_t n, int flag, size_t room, const char *format, ...) {
    va_list arg;
    int result;

    va_start(arg, format);
    result = __vsnprintf_chk(s, n, flag, room, format, arg);
    va_end(arg);

    return result;
}

int
__vsprintf_chk(char *s, int flag, size_t room, const char *format, va_list arg) {
    int result;

    (void) flag;

    /* vsnprintf() takes no larger size */
    if (room > INT_MAX)
        return vsprintf(s, format, arg);

    /* Nothing is written if the room is 0, and then any result is too long */
    result = vsnprintf(s, room, format, arg);
    if (result >= 0 && (size_t) result >= room)
        __chk_fail();

    return result;
}

int
__sprintf_chk(char *s, int flag, size_t room, const char *format, ...) {
    va_list arg;
    int result;

    va_start(arg, format);
    result = __vsprintf_chk(s, flag, room, format, arg);
    va_end(arg);

    return result;
}

int
__vfprintf_chk(FILE *stream, int flag, const char *format, va_list arg) {
    (void) flag;

    return vfprintf(stream, format, arg);
}

int
__vprintf_chk(int flag, const char *format, va_list arg) {
    (void) flag;

    return vprintf(format, arg);
}

int
__fprintf_chk(FILE *stream, int flag, const char *format, ...) {
    va_list arg;
    int result;

    va_start(arg, format);
    result = __vfprintf_chk(stream, flag, format, arg);
    va_end(arg);

    return result;
}

int
__printf_chk(int flag, const char *format, ...) {
    va_list arg;
    int result;

    va_start(arg, format);
    result = __vprintf_chk(flag, format, arg);
    va_end(arg);

    return result;
}

/****************************************************************************/

char *
__fgets_chk(char *s, size_t room, int n, FILE *stream) {
    if (n > 0 && (size_t) n > room)
        __chk_fail();
    return fgets(s, n, stream);
}

size_t
__fread_chk(void *s, size_t room, size_t size, size_t count, FILE *stream) {
    /* Not SIZE * COUNT, which may be too large for a size_t */
    if (count != 0 && size > room / count && room != (size_t) -1)
        __chk_fail();
    return fread(s, size, count, stream);
}
