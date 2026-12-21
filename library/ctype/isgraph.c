/*
* $Id: ctype_isgraph.c,v 1.6 2025-06-30 12:04:22 clib4devs Exp $
*/

#ifndef _CTYPE_HEADERS_H
#include "ctype_headers.h"
#endif /* _CTYPE_HEADERS_H */

#undef isgraph

int
isgraph(int c) {
	return (__ctype_class(c) & (__CTYPE_PUNCT | _U | _L | _N));
}
