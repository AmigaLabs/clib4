/*
 * $Id: fortify.h,v 1.0 2026-12-31 12:00:00 clib4devs Exp $
 *
 * For the headers that have checked forms of their functions. They include
 * this if _FORTIFY_SOURCE is in effect (see features.h) and then define those
 * forms if __fortify_function is defined. Where the compiler knows the size
 * of a buffer, a call that would write behind it ends the program.
 *
 * The functions are inline only: the address of memcpy() is that of the
 * library's function.
 */
#ifndef _SYS_FORTIFY_H
#define _SYS_FORTIFY_H

#include <features.h>

/* clang calls itself GCC 4.2, but has no __builtin_va_arg_pack() */
#if defined __USE_FORTIFY_LEVEL && __USE_FORTIFY_LEVEL > 0 && __GNUC_PREREQ(4, 3) && !defined __clang__

#define __fortify_function extern __inline __attribute__((__always_inline__, __gnu_inline__, __artificial__))

/* To the end of the whole object, and with _FORTIFY_SOURCE=2 to the end of the member for strings */
#define __fortify_room(buffer) __builtin_object_size(buffer, 0)
#define __fortify_string_room(buffer) __builtin_object_size(buffer, __USE_FORTIFY_LEVEL > 1)

#endif

#endif /* _SYS_FORTIFY_H */
