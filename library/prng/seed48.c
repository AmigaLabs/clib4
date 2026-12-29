/*
 * $Id: stdlib_seed48.c,v 1.0 2022-08-06 10:36:26 clib4devs Exp $
*/
#ifndef _STDLIB_HEADERS_H
#include "../stdlib/stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#include "rand48.h"

unsigned short *
seed48(unsigned short s[3]) {
    unsigned short *p = __CLIB4->__rand48_old;
    memcpy(p, __seed48, 3 * sizeof *p);
    memcpy(__seed48, s, 3 * sizeof *p);
    return p;
}