/*
 * $Id: locale_setlocale.c,v 1.5 2006-01-08 12:04:23 clib4devs Exp $
*/

#ifndef _LOCALE_HEADERS_H
#include "locale_headers.h"
#endif /* _LOCALE_HEADERS_H */

#include <proto/diskfont.h>
#include <diskfont/diskfonttag.h>

/* Determine MB_CUR_MAX from an opened locale's loc_CodeSet using
 * ObtainCharsetInfo() to get the MIME charset name, then set the
 * appropriate maximum multi-byte length. Also builds a "C-<encoding>"
 * string in locale_name_out (which must be at least MAX_LOCALE_NAME_LEN)
 * so that _current_locale stays in the format expected by wchar functions.
 * Returns the MB_CUR_MAX value to use.
 */
static int
__set_mb_cur_max_from_locale(struct _clib4 *__clib4, struct Locale *loc,
                             char *locale_name_out, int locale_name_size) {
    int mb_max = 1;

    if (loc != NULL && __clib4->__DiskfontBase != NULL) {
        DECLARE_FONTBASE_R(__clib4);
        uint32 codeset = loc->loc_CodeSet;
        /* loc_CodeSet 0 means "unspecified", treated as ISO-8859-1 (codeset 4) */
        if (codeset == 0)
            codeset = 4;

        const char *mime = (const char *) ObtainCharsetInfo(
            DFCS_NUMBER, codeset, DFCS_MIMENAME);

        if (mime != NULL) {
            /* Build "C-<MIMENAME>" for _current_locale compatibility */
            snprintf(locale_name_out, locale_name_size, "C-%s", mime);

            /* Set MB_CUR_MAX based on the MIME charset name */
            if (strcmp(mime, "UTF-8") == 0)
                mb_max = 4;  /* RFC 3629 limits UTF-8 to 4 bytes */
            else if (strncmp(mime, "ISO-8859", 8) == 0 ||
                     strcmp(mime, "US-ASCII") == 0)
                mb_max = 1;
            else if (strcmp(mime, "Shift_JIS") == 0 ||
                     strcmp(mime, "EUC-JP") == 0 ||
                     strcmp(mime, "EUC-KR") == 0 ||
                     strcmp(mime, "Big5") == 0 ||
                     strcmp(mime, "GB2312") == 0)
                mb_max = 2;
            else if (strcmp(mime, "ISO-2022-JP") == 0)
                mb_max = 8;
        } else {
            /* ObtainCharsetInfo failed — fall back to single-byte */
            snprintf(locale_name_out, locale_name_size, "C-ISO-8859-1");
        }
    } else {
        /* No locale or no diskfont — default to single-byte */
        snprintf(locale_name_out, locale_name_size, "C-UTF-8");
    }

    return mb_max;
}

/* Determine MB_CUR_MAX from a "C-<encoding>" style locale name string.
 * This is the legacy path used when the locale name already contains an
 * encoding suffix (e.g. "C-UTF-8", "C-SJIS").
 */
static int
__mb_cur_max_from_name(const char *locale) {
    int mb_max = 1;
    const char *enc = NULL;

    /* Look for encoding after "C-" or "C." prefix */
    if (locale[0] == 'C' && (locale[1] == '-' || locale[1] == '.'))
        enc = locale + 2;
    /* Also handle "XX_YY.encoding" POSIX format */
    else if (strchr(locale, '.') != NULL)
        enc = strchr(locale, '.') + 1;

    if (enc != NULL) {
        switch (enc[0]) {
            case 'U': case 'u': /* UTF-8 */
                mb_max = 4;
                break;
            case 'J': case 'j': /* JIS */
                mb_max = 8;
                break;
            case 'E': case 'e': /* EUC-JP */
            case 'S': case 's': /* SJIS / Shift_JIS */
                mb_max = 2;
                break;
            case 'I': case 'i': /* ISO-8859-* */
            default:
                mb_max = 1;
        }
    }

    return mb_max;
}

/* The longest name setlocale() reports for one category */
#define LOCALE_REPORTED_NAME_LEN 64

/* The category names used in the name of a mixed locale, by category */
static const char *const category_names[NUM_LOCALES] = {
    "LC_ALL", "LC_COLLATE", "LC_CTYPE", "LC_MONETARY", "LC_NUMERIC", "LC_TIME", "LC_MESSAGES",
    "LC_PAPER", "LC_NAME", "LC_ADDRESS", "LC_TELEPHONE", "LC_MEASUREMENT", "LC_IDENTIFICATION"
};

/* ISO 639-1 codes for locale.library's language names. A language name
 * is matched on its first characters, which are plain ASCII. */
static const struct {
    const char *language;
    const char *code;
} language_codes[] = {
    { "english", "en" },
    { "deutsch", "de" },
    { "fran", "fr" },
    { "italiano", "it" },
    { "espa", "es" },
    { "nederlands", "nl" },
    { "svenska", "sv" },
    { "norsk", "nb" },
    { "dansk", "da" },
    { "suomi", "fi" },
    { "polski", "pl" },
    { "portugu", "pt" },
    { "magyar", "hu" },
    { "catal", "ca" },
    { "hrvatski", "hr" },
    { "srpski", "sr" },
    { "slovensko", "sl" },
    { "russian", "ru" },
    { "greek", "el" },
    { "turkish", "tr" },
    { "czech", "cs" },
    { "slovak", "sk" },
    { "eesti", "et" },
    { "japanese", "ja" },
    { "korean", "ko" },
    { "chinese", "zh" },
};

/* ISO 3166 two-letter codes for the three-letter country codes
 * locale.library keeps in loc_CountryCode */
static const char country_codes[][6] = {
    "ARG" "AR", "AUS" "AU", "AUT" "AT", "BEL" "BE", "BGR" "BG", "BRA" "BR",
    "CAN" "CA", "CHE" "CH", "CHN" "CN", "CZE" "CZ", "DEU" "DE", "DNK" "DK",
    "ESP" "ES", "EST" "EE", "FIN" "FI", "FRA" "FR", "GBR" "GB", "GRC" "GR",
    "HRV" "HR", "HUN" "HU", "IRL" "IE", "ISL" "IS", "ITA" "IT", "JPN" "JP",
    "KOR" "KR", "LTU" "LT", "LUX" "LU", "LVA" "LV", "MEX" "MX", "NLD" "NL",
    "NOR" "NO", "NZL" "NZ", "POL" "PL", "PRT" "PT", "ROU" "RO", "RUS" "RU",
    "SRB" "RS", "SVK" "SK", "SVN" "SI", "SWE" "SE", "TUR" "TR", "TWN" "TW",
    "UKR" "UA", "USA" "US", "ZAF" "ZA",
};

/* What a locale name selects, worked out before it is made current */
struct locale_choice {
    struct Locale *loc;                         /* NULL for the C locale */
    char name[LOCALE_REPORTED_NAME_LEN];        /* the name setlocale() reports */
    char encoding[LOCALE_ENCODING_LEN];         /* "C" or "C-<codeset>" */
    int mb_max;
};

/* The name of a locale opened from locale.library, in the form
 * "<language>[_<TERRITORY>].<codeset>" (e.g. "en_GB.ISO-8859-1"), made from
 * its language, its country code and the codeset in its encoding name.
 * A name of this form is not a locale.library name, so setlocale() opens
 * the system default locale for it again: the name of the default locale
 * selects that locale. */
static void
name_from_locale(struct Locale *loc, const char *encoding, char *name, size_t size) {
    char language[16];
    char territory[4];
    const char *s = (loc->loc_LanguageName != NULL) ? (const char *) loc->loc_LanguageName : "";
    uint32 country = loc->loc_CountryCode;
    size_t i, n;
    int shift;

    /* The language: its ISO 639 code, else the language name in lower case */
    language[0] = '\0';
    for (i = 0; i < sizeof(language_codes) / sizeof(language_codes[0]); i++) {
        if (strncasecmp(s, language_codes[i].language, strlen(language_codes[i].language)) == SAME) {
            strcpy(language, language_codes[i].code);
            break;
        }
    }
    if (language[0] == '\0') {
        for (n = 0; s[n] != '\0' && s[n] != '.' && n < sizeof(language) - 1; n++) {
            if (!((s[n] >= 'a' && s[n] <= 'z') || (s[n] >= 'A' && s[n] <= 'Z')))
                break;
            language[n] = s[n] | 0x20;
        }
        language[n] = '\0';
        if (n < 2)
            strcpy(language, "und");
    }

    /* The territory: the country code packed into loc_CountryCode, of two
     * or (as locale.library sets it) three letters, as a two-letter code */
    n = 0;
    for (shift = 24; shift >= 0; shift -= 8) {
        char c = (char) ((country >> shift) & 0xff);

        if (c == '\0')
            continue;
        if (c < 'A' || c > 'Z' || n == 3) {
            n = 0;
            break;
        }
        territory[n++] = c;
    }
    territory[n] = '\0';
    if (n == 3) {
        for (i = 0; i < sizeof(country_codes) / sizeof(country_codes[0]); i++) {
            if (strncmp(country_codes[i], territory, 3) == SAME) {
                strcpy(territory, country_codes[i] + 3);
                break;
            }
        }
        if (i == sizeof(country_codes) / sizeof(country_codes[0]))
            territory[0] = '\0';
    } else if (n != 2) {
        territory[0] = '\0';
    }

    snprintf(name, size, "%s%s%s.%s", language, territory[0] ? "_" : "", territory,
             (strncmp(encoding, "C-", 2) == SAME) ? encoding + 2 : "ISO-8859-1");
}

/* Works out what a locale name selects for one category. The locale.library
 * locale it opens, if any, belongs to the caller. Returns 0, or an errno
 * value if the name cannot be honoured. */
static int
choose_locale(struct _clib4 *__clib4, const char *locale, struct locale_choice *c) {
    DECLARE_LOCALEBASE_R(__clib4);

    c->loc = NULL;
    c->mb_max = 1;

    if (strcmp(locale, "C") == SAME || strcmp(locale, "POSIX") == SAME) {
        /* The C locale: no locale.library locale */
        strcpy(c->name, "C");
        strcpy(c->encoding, "C");
    } else if (locale[0] == 'C' && (locale[1] == '-' || locale[1] == '.')) {
        /* The C locale with a codeset (e.g. "C.UTF-8", "C-ISO-8859-1"), named
         * "C.<codeset>"; its encoding is "C-<codeset>", the form the wide
         * character functions look for. */
        const char *codeset = locale + 2;

        if (codeset[0] == '\0')
            return ENOENT;
        if (strlen(codeset) > ENCODING_LEN)
            return ENAMETOOLONG;

        if (strcasecmp(codeset, "UTF-8") == SAME || strcasecmp(codeset, "UTF8") == SAME)
            codeset = "UTF-8";

        snprintf(c->name, sizeof(c->name), "C.%s", codeset);
        snprintf(c->encoding, sizeof(c->encoding), "C-%s", codeset);
        c->mb_max = __mb_cur_max_from_name(c->encoding);
    } else {
        /* "" is the system default locale (POSIX). Any other name is tried
         * as a locale.library locale name; if there is none of that name,
         * the system default locale is used. */
        if (strlen(locale) >= MAX_LOCALE_NAME_LEN)
            return ENAMETOOLONG;

        if (LocaleBase == NULL)
            return ENOENT;

        if (locale[0] != '\0')
            c->loc = OpenLocale((STRPTR) locale);
        if (c->loc == NULL)
            c->loc = OpenLocale(NULL);
        if (c->loc == NULL)
            return ENOENT;

        c->mb_max = __set_mb_cur_max_from_locale(__clib4, c->loc, c->encoding, sizeof(c->encoding));
        name_from_locale(c->loc, c->encoding, c->name, sizeof(c->name));
    }

    return 0;
}

static void
release_choice(struct _clib4 *__clib4, struct locale_choice *c) {
    DECLARE_LOCALEBASE_R(__clib4);

    if (c->loc != NULL) {
        CloseLocale(c->loc);
        c->loc = NULL;
    }
}

/* Makes a choice current for one category (not LC_ALL). Only LC_CTYPE sets
 * the encoding of the wide character functions and MB_CUR_MAX. */
static void
set_category(struct _clib4 *__clib4, int category, struct locale_choice *c) {
    DECLARE_LOCALEBASE_R(__clib4);

    /* Close this single locale unless it's actually just a
     * copy of the 'all' locale entry.
     */
    if (__clib4->__locale_table[category] != NULL &&
        __clib4->__locale_table[category] != __clib4->__locale_table[LC_ALL]) {
        assert(LocaleBase != NULL);
        CloseLocale(__clib4->__locale_table[category]);
    }

    __clib4->__locale_table[category] = c->loc;
    strcpy(__clib4->__locale_name_table[category], c->name);

    if (category == LC_CTYPE) {
        strcpy(__clib4->__locale_ctype_encoding, c->encoding);
        __clib4->_current_locale = __clib4->__locale_ctype_encoding;
        MB_CUR_MAX = c->mb_max;
        __ctype_set_charset(__clib4, __clib4->__locale_ctype_encoding);
    }
}

/* The name setlocale(LC_ALL, NULL) returns: the categories' name if they
 * all have the same one, otherwise "LC_COLLATE=<name>;LC_CTYPE=<name>;..."
 * with every category, which setlocale(LC_ALL, ...) accepts back. */
static void
update_all_name(struct _clib4 *__clib4) {
    char *all = __clib4->__locale_all_name;
    BOOL same = TRUE;
    size_t len;
    int i;

    for (i = LC_ALL + 1; i < NUM_LOCALES; i++) {
        if (strcmp(__clib4->__locale_name_table[i], __clib4->__locale_name_table[LC_ALL + 1]) != SAME) {
            same = FALSE;
            break;
        }
    }

    if (same) {
        strcpy(all, __clib4->__locale_name_table[LC_ALL + 1]);
    } else {
        all[0] = '\0';
        for (i = LC_ALL + 1, len = 0; i < NUM_LOCALES && len < LOCALE_ALL_NAME_LEN; i++)
            len += snprintf(all + len, LOCALE_ALL_NAME_LEN - len, "%s%s=%s", (i > LC_ALL + 1) ? ";" : "",
                            category_names[i], __clib4->__locale_name_table[i]);
    }

    strcpy(__clib4->__locale_name_table[LC_ALL], (same) ? all : "");
}

/* setlocale(LC_ALL, "LC_COLLATE=<name>;LC_CTYPE=<name>;...") as returned
 * for a mixed locale: every category named is set, the others are left
 * as they are; nothing changes if a part is wrong. Returns 0 or an errno
 * value. */
static int
set_mixed_locale(struct _clib4 *__clib4, const char *locale) {
    struct locale_choice choice[NUM_LOCALES];
    BOOL given[NUM_LOCALES];
    char value[LOCALE_REPORTED_NAME_LEN];
    const char *s = locale;
    int error = 0;
    int i;

    for (i = 0; i < NUM_LOCALES; i++) {
        given[i] = FALSE;
        choice[i].loc = NULL;
    }

    while (*s != '\0') {
        const char *equals = strchr(s, '=');
        const char *end;
        size_t len;

        if (equals == NULL) {
            error = ENOENT;
            break;
        }

        for (i = LC_ALL + 1; i < NUM_LOCALES; i++) {
            if (strlen(category_names[i]) == (size_t) (equals - s) && strncmp(s, category_names[i], equals - s) == SAME)
                break;
        }
        if (i == NUM_LOCALES || given[i]) {
            error = ENOENT;
            break;
        }

        end = strchr(equals + 1, ';');
        if (end == NULL)
            end = equals + 1 + strlen(equals + 1);

        len = end - (equals + 1);
        if (len >= sizeof(value)) {
            error = ENAMETOOLONG;
            break;
        }
        memcpy(value, equals + 1, len);
        value[len] = '\0';

        error = choose_locale(__clib4, value, &choice[i]);
        if (error != 0)
            break;
        given[i] = TRUE;

        s = (*end == ';') ? end + 1 : end;
    }

    for (i = LC_ALL + 1; i < NUM_LOCALES; i++) {
        if (!given[i])
            continue;
        if (error == 0)
            set_category(__clib4, i, &choice[i]);
        else
            release_choice(__clib4, &choice[i]);
    }

    return error;
}

/* setlocale() — set or query the program's locale.
 *
 * Bridges POSIX locale names to AmigaOS locale.library:
 * - NULL locale: query current locale name without changing it
 * - "": activate system default locale via OpenLocale(NULL)
 * - "C" or "POSIX": use the C locale (no AmigaOS locale)
 * - "C.<codeset>" (or "C-<codeset>"): C locale with explicit charset for wchar functions
 * - Other names: try OpenLocale() directly, fall back to system default
 *
 * The names returned are "C", "C.<codeset>" or, for a locale.library
 * locale, "<language>[_<TERRITORY>].<codeset>", and each selects the same
 * locale when it is passed back. The encoding of LC_CTYPE is kept apart in
 * "C-<MIMENAME>" form (e.g. "C-UTF-8", "C-ISO-8859-1") for clib4's wchar
 * functions, which parse _current_locale to determine it.
 */
char *
setlocale(int category, const char *locale) {
    char *result = NULL;
    struct _clib4 *__clib4 = __CLIB4;
    int error;

    ENTER();

    SHOWVALUE(category);

    if (locale == NULL)
        SHOWPOINTER(locale);
    else
        SHOWSTRING(locale);

    __locale_lock(__clib4);

    if (category < LC_ALL || category > LC_MAX) {
        SHOWMSG("invalid category");

        __set_errno(EINVAL);
        goto out;
    }

    if (locale != NULL) {
        if (category == LC_ALL && strchr(locale, '=') != NULL) {
            error = set_mixed_locale(__clib4, locale);
        } else {
            struct locale_choice choice;

            error = choose_locale(__clib4, locale, &choice);
            if (error == 0) {
                if (category == LC_ALL) {
                    int i;

                    SHOWMSG("closing all locales");
                    __close_all_locales(__clib4);

                    SHOWMSG("reinitializing all locales");

                    for (i = 0; i < NUM_LOCALES; i++) {
                        __clib4->__locale_table[i] = choice.loc;
                        strcpy(__clib4->__locale_name_table[i], choice.name);
                    }

                    strcpy(__clib4->__locale_ctype_encoding, choice.encoding);
                    __clib4->_current_locale = __clib4->__locale_ctype_encoding;
                    MB_CUR_MAX = choice.mb_max;
                    __ctype_set_charset(__clib4, __clib4->__locale_ctype_encoding);
                } else {
                    SHOWMSG("reinitializing the locale");

                    set_category(__clib4, category, &choice);
                }
            }
        }

        if (error != 0) {
            SHOWMSG("couldn't set the locale");

            __set_errno(error);
            goto out;
        }

        update_all_name(__clib4);
    }

    result = (category == LC_ALL) ? __clib4->__locale_all_name : __clib4->__locale_name_table[category];
    SHOWSTRING(result);

out:
    __clib4->_current_category = category;

    __locale_unlock(__clib4);

    RETURN(result);
    return result;
}

