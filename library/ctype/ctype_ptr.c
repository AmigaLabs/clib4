/*
 * $Id: ctype_ptr.c,v 1.0 2026-12-21 12:00:00 clib4devs Exp $
*/

/*
 * The program's copy of the <ctype.h> tables (ctype_.c). The <ctype.h> macros
 * read __ctype_ptr, which is linked into each program, as data cannot be
 * reached through the library's interface. When the program starts it is
 * pointed at the class table the library keeps for this program, which
 * setlocale(LC_CTYPE, ...) rewrites in place, so the macros follow the locale.
 * The constructor is in this object, which defines __ctype_ptr, so that every
 * program that uses the macros links it.
 */
#include "ctype_.c"

static void __attribute__((constructor, used))
__ctype_ptr_init(void) {
    __ctype_ptr = __get_ctype_table();
}
