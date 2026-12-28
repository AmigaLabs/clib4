/*
 * $Id: ctype_locale.c,v 1.0 2026-12-21 12:00:00 clib4devs Exp $
*/

#ifndef _CTYPE_HEADERS_H
#include "ctype_headers.h"
#endif /* _CTYPE_HEADERS_H */

#ifndef _WCHAR_HEADERS_H
#include "wchar_headers.h"
#endif /* _WCHAR_HEADERS_H */

#include <wctype.h>
#include <strings.h>

/*
 * <ctype.h> in the process' LC_CTYPE. In the C locale and in multibyte
 * encodings only 0..127 are characters; in a single-byte charset (ISO-8859-x,
 * the CP/windows code pages) the bytes 0x80..0xFF are classified and case
 * mapped by the Unicode character each one stands for.
 */

extern wchar_t __iso_8859_conv[14][0x60];
extern wchar_t __cp_conv[27][0x80];

/* "ISO-8859-<n>", "ISO8859-<n>", "ISO_8859-<n>" (any case): n, else 0 */
static int
iso_8859_number(const char *cs) {
	if (strncasecmp(cs, "ISO", 3) != 0)
		return 0;
	cs += 3;
	if (*cs == '-' || *cs == '_')
		cs++;
	if (strncmp(cs, "8859", 4) != 0)
		return 0;
	cs += 4;
	if (*cs == '-' || *cs == '_')
		cs++;
	return (int) strtol(cs, NULL, 10);
}

/* "CP<n>", "windows-<n>", "IBM<n>" (any case): the code page index, else -1 */
static int
code_page_index(const char *cs) {
	if (strncasecmp(cs, "CP", 2) == 0)
		return __cp_val_index((int) strtol(cs + 2, NULL, 10));
	if (strncasecmp(cs, "windows-", 8) == 0)
		return __cp_val_index((int) strtol(cs + 8, NULL, 10));
	if (strncasecmp(cs, "IBM", 3) == 0)
		return __cp_val_index((int) strtol(cs + 3, NULL, 10));
	return -1;
}

void
__ctype_set_charset(struct _clib4 *__clib4, const char *encoding) {
	char *table = __clib4->__ctype_class_table + 128;
	unsigned char *lower = __clib4->__ctype_lower;
	unsigned char *upper = __clib4->__ctype_upper;
	wint_t uni[128];
	int iso = -1, cp = -1, latin1 = 0;
	int c;

	/* The C locale */
	for (c = 0; c < 256; c++) {
		table[c] = _ctype_[1 + c];
		lower[c] = upper[c] = (unsigned char) c;
	}
	for (c = 'A'; c <= 'Z'; c++) {
		lower[c] = (unsigned char) (c - 'A' + 'a');
		upper[c - 'A' + 'a'] = (unsigned char) c;
	}
	for (c = -128; c < 0; c++)
		table[c] = 0;

	if (encoding == NULL || strncmp(encoding, "C-", 2) != 0)
		return;
	encoding += 2;

	int n = iso_8859_number(encoding);
	if (n == 1)
		latin1 = 1;
	else if (n > 1)
		iso = __iso_8859_val_index(n);
	else
		cp = code_page_index(encoding);
	if (!latin1 && iso < 0 && cp < 0)
		return;

	/* The Unicode character of each byte 0x80..0xFF (0: none) */
	for (c = 0x80; c < 0x100; c++) {
		if (latin1)
			uni[c - 0x80] = (wint_t) c;
		else if (iso >= 0)
			uni[c - 0x80] = (c < 0xA0) ? (wint_t) c : (wint_t) __iso_8859_conv[iso][c - 0xA0];
		else
			uni[c - 0x80] = (wint_t) __cp_conv[cp][c - 0x80];
	}

	for (c = 0x80; c < 0x100; c++) {
		wint_t u = uni[c - 0x80];
		char class;

		if (u == 0 || u == 0xFFFD)
			class = 0;                          /* not assigned */
		else if (u < 0x20 || (u >= 0x7F && u < 0xA0))
			class = _C;                         /* C0/C1 control */
		else if (u == 0xA0)
			class = _B;                         /* no-break space: printable, not graphic */
		else if (__iswalpha_unicode(u)) {
			if (__towupper_unicode(u) == u && __towlower_unicode(u) != u)
				class = _U;
			else
				class = _L;                     /* lower case, or a letter without case */
		} else
			class = __CTYPE_PUNCT;              /* any other printable character */

		table[c] = class;
		/* A signed char's value; -1 stays 0, as it is EOF */
		if (c != 0xFF)
			table[c - 256] = class;
	}

	/* The case maps, where the other case is a byte of the same charset */
	for (c = 0x80; c < 0x100; c++) {
		wint_t u = uni[c - 0x80], v;
		int d;

		if (table[c] & _U)
			v = __towlower_unicode(u);
		else if (table[c] & _L)
			v = __towupper_unicode(u);
		else
			continue;
		if (v == u)
			continue;
		for (d = 0x80; d < 0x100; d++) {
			if (uni[d - 0x80] == v) {
				if (table[c] & _U)
					lower[c] = (unsigned char) d;
				else
					upper[c] = (unsigned char) d;
				break;
			}
		}
	}
}

/* The class table of the calling process, as __ctype_ptr wants it (index -128
 * to 255): ctype/ctype_ptr.c points a program's __ctype_ptr here. */
const char *
__get_ctype_table(void) {
	return __CLIB4->__ctype_class_table + 128;
}
