/*
* $Id: ctype_tolower.c,v 1.6 2025-06-30 12:04:22 clib4devs Exp $
*/

#ifndef _CTYPE_HEADERS_H
#include "ctype_headers.h"
#endif /* _CTYPE_HEADERS_H */

#undef tolower

/* The case map of the process' LC_CTYPE (ctype/ctype_locale.c). EOF, and any
 * value that is no unsigned char, comes back as it is. */
int
tolower(int c) {
	if (c < 0 || c > 255)
		return c;
	return __CLIB4->__ctype_lower[c];
}
