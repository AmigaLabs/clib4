/*
 * $Id: time_strftime.c,v 1.19 2006-04-05 06:43:56 clib4devs Exp $
*/

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

#ifndef _LOCALE_HEADERS_H
#include "locale_headers.h"
#endif /* _LOCALE_HEADERS_H */

struct format_hook_data {
    char *buffer;
    int max_size;
    int len;
};

static void
format_hook_function(
        struct Hook *hook,
        struct Locale *unused_locale,
        ULONG c) {
    struct format_hook_data *data = hook->h_Data;
    (void) (unused_locale);

    if (c != '\0') {
        if (data->max_size > 0) {
            /* There's still room for another character. */
            (*data->buffer++) = (char) c;

            data->len++;

            data->max_size--;
        } else {
            /* Indicate that the buffer was too short. */
            data->len = 0;
        }
    }
}

STATIC VOID
store_string_via_hook(const char *string, int len, struct Hook *hook) {
    DECLARE_UTILITYBASE();

    assert(string != NULL && hook != NULL);
    assert(UtilityBase != NULL);

    if (len < 0)
        len = strlen(string);

    while (len-- > 0)
        CallHookPkt(hook, NULL, (APTR)((ULONG)(*string++)));
}

/* A signed number, with at least MIN_LEN digits after the sign. */
STATIC VOID
store_signed_number_via_hook(long long number, size_t min_len, struct Hook *hook) {
    char buffer[16];
    char *s = buffer;

    if (number < 0) {
        (*s++) = '-';
        number = -number;
    }

    /* The year of a struct tm is an int plus 1900: its size fits in 32 bits */
    __number_to_string((unsigned int) number, s, sizeof(buffer) - 1, min_len);
    store_string_via_hook(buffer, -1, hook);
}

/* The algorithm for calculating the ISO 8601 week number value comes from
   the "Calendar FAQ" at <http://www.tondering.dk/claus/calendar.html>. */
inline static int
julian_day(int day, int month, int year) {
    int a, y, m, result;

    a = (14 - month) / 12;
    y = year + 4800 - a;
    m = month + 12 * a - 3;

    result = day + (153 * m + 2) / 5 + 365 * y + (y / 4) - (y / 100) + (y / 400) - 32045;

    return (result);
}

static void
iso8601_calendar_week_and_year(int day, int month, int year, int *week_ptr, int *year_ptr) {
    int J = julian_day(day, month, year);
    int d1, d4, L;
    int week;

    d4 = (J + 31741 - (J % 7)) % 146097 % 36524 % 1461;
    L = d4 / 1460;
    d1 = ((d4 - L) % 365) + L;

    week = (d1 / 7) + 1;

    if (month == 1 && week > 51)
        year--;
    else if (month == 12 && week == 1)
        year++;

    if (week_ptr != NULL)
        (*week_ptr) = week;

    if (year_ptr != NULL)
        (*year_ptr) = year;
}

/* A name in the language of LOCALE; the C locale's NAME without a locale, and
   where it has none: English is built in, and its strings may be empty. */
static const char *
locale_name(struct Locale *locale, uint32 id, const char *name) {
    const char *str = NULL;

    if (locale != NULL) {
        DECLARE_LOCALEBASE();

        str = GetLocaleStr(locale, id);
    }

    return (str != NULL && str[0] != '\0') ? str : name;
}

/* LOCALE gives the names of days and months and AM/PM; NULL is the C locale. */
static void
format_date(struct Locale *locale, const char *format, const struct tm *tm, struct Hook *hook) {
    int gmt_offset;
    int week_number;
    int year_number;
    int hour;
    char buffer[40] = {0};
    const char *str;
    const char *conversion;
    char c;
    struct _clib4 *__clib4 = __CLIB4;

    assert(format != NULL && tm != NULL && hook != NULL);

    while ((c = (*format++)) != '\0') {
        /* This is the simple case. */
        if (c != '%') {
            store_string_via_hook(&c, 1, hook);
            continue;
        }

        /* OK, what kind of format is expected? */
        conversion = format - 1;
        c = (*format++);

        /* For C99, check if the 'E' or 'O' modifiers are present. If so,
           skip them for now. */
        if (c == 'E' || c == 'O')
            c = (*format++);

        /* We stop if the string ends here. Hm... should this count as an error? */
        if (c == '\0')
            break;

        switch (c) {
            /* Abbreviated weekday name ("Sun"). */
            case 'a':

                assert(0 <= tm->tm_wday && tm->tm_wday <= 6);

                if (0 <= tm->tm_wday && tm->tm_wday <= 6)
                    str = locale_name(locale, ABDAY_1 + tm->tm_wday, __abbreviated_week_day_names[tm->tm_wday]);
                else
                    str = "-";

                store_string_via_hook(str, -1, hook);
                break;

                /* Full weekday name ("Sunday"). */
            case 'A':

                assert(0 <= tm->tm_wday && tm->tm_wday <= 6);

                if (0 <= tm->tm_wday && tm->tm_wday <= 6)
                    str = locale_name(locale, DAY_1 + tm->tm_wday, __week_day_names[tm->tm_wday]);
                else
                    str = "-";

                store_string_via_hook(str, -1, hook);
                break;

                /* Abbreviated month name ("Jan"). */
            case 'b':

                assert(0 <= tm->tm_mon && tm->tm_mon <= 11);

                if (0 <= tm->tm_mon && tm->tm_mon <= 11)
                    str = locale_name(locale, ABMON_1 + tm->tm_mon, __abbreviated_month_names[tm->tm_mon]);
                else
                    str = "-";

                store_string_via_hook(str, -1, hook);
                break;

                /* Full month name ("January"). */
            case 'B':

                assert(0 <= tm->tm_mon && tm->tm_mon <= 11);

                if (0 <= tm->tm_mon && tm->tm_mon <= 11)
                    str = locale_name(locale, MON_1 + tm->tm_mon, __month_names[tm->tm_mon]);
                else
                    str = "";

                store_string_via_hook(str, -1, hook);
                break;

                /* Locale specific date and time ("%a %b %e %T %Y"). */
            case 'c':

                format_date(locale, "%a %b %e %T %Y", tm, hook);
                break;

                /* The year divided by 100 and truncated ("20" for 2026; C99). */
            case 'C':

                store_signed_number_via_hook((1900LL + tm->tm_year) / 100, 2, hook);
                break;

                /* Day of the month ("01"-"31"). */
            case 'd':

                assert(1 <= tm->tm_mday && tm->tm_mday <= 31);

                __number_to_string((unsigned int) tm->tm_mday, buffer, sizeof(buffer), 2);
                store_string_via_hook(buffer, 2, hook);
                break;

                /* Date ("12/31/00"; C99) */
            case 'D':

                format_date(locale, "%m/%d/%y", tm, hook);
                break;

                /* Day of the month with a leading space rather than a zero (" 1"-"31"; C99). */
            case 'e':

                assert(1 <= tm->tm_mday && tm->tm_mday <= 31);

                __number_to_string((unsigned int) tm->tm_mday, buffer, sizeof(buffer), 2);
                if (buffer[0] == '0')
                    buffer[0] = ' ';

                store_string_via_hook(buffer, 2, hook);
                break;

                /* ISO 8601 date format ("2005-05-14"; C99). */
            case 'F':

                format_date(locale, "%Y-%m-%d", tm, hook);
                break;

                /* The last two digits of the week-based year ("00"-"99"; C99). */
            case 'g':

                assert(1 <= tm->tm_mday && tm->tm_mday <= 31);
                assert(0 <= tm->tm_mon && tm->tm_mon <= 11);

                iso8601_calendar_week_and_year(tm->tm_mday, tm->tm_mon + 1, tm->tm_year + 1900, NULL, &year_number);
                year_number %= 100;
                if (year_number < 0)
                    year_number = -year_number;

                __number_to_string((unsigned int) year_number, buffer, sizeof(buffer), 2);
                store_string_via_hook(buffer, 2, hook);
                break;

                /* The number of the week-based year ("2005"; C99). */
            case 'G':

                assert(1 <= tm->tm_mday && tm->tm_mday <= 31);
                assert(0 <= tm->tm_mon && tm->tm_mon <= 11);

                iso8601_calendar_week_and_year(tm->tm_mday, tm->tm_mon + 1, tm->tm_year + 1900, NULL, &year_number);
                store_signed_number_via_hook(year_number, 1, hook);
                break;

                /* Abbreviated month name ("Jan"; C99). */
            case 'h':

                format_date(locale, "%b", tm, hook);
                break;

                /* Hour ("00"-"23"). */
            case 'H':

                assert(0 <= tm->tm_hour && tm->tm_hour <= 23);

                __number_to_string((unsigned int) tm->tm_hour, buffer, sizeof(buffer), 2);
                store_string_via_hook(buffer, 2, hook);
                break;

                /* Hour ("01"-"12"). */
            case 'I':

                assert(0 <= tm->tm_hour && tm->tm_hour <= 23);

                hour = tm->tm_hour % 12;
                if (hour == 0)
                    hour = 12;

                __number_to_string(hour, buffer, sizeof(buffer), 2);
                store_string_via_hook(buffer, 2, hook);
                break;

                /* Day of the year ("001"-"366"). */
            case 'j':

                __number_to_string(1 + __calculate_days_per_date(tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday) -
                                   __calculate_days_per_date(tm->tm_year + 1900, 1, 1), buffer, sizeof(buffer), 3);
                store_string_via_hook(buffer, -1, hook);
                break;

                /* Month ("01"-"12"). */
            case 'm':

                assert(0 <= tm->tm_mon && tm->tm_mon <= 11);

                __number_to_string((unsigned int) tm->tm_mon + 1, buffer, sizeof(buffer), 2);
                store_string_via_hook(buffer, 2, hook);
                break;

                /* Minute ("00"-"59"). */
            case 'M':

                assert(0 <= tm->tm_min && tm->tm_min <= 59);

                __number_to_string((unsigned int) tm->tm_min, buffer, sizeof(buffer), 2);
                store_string_via_hook(buffer, 2, hook);
                break;

                /* Line feed character (C99). */
            case 'n':

                store_string_via_hook("\n", 1, hook);
                break;

                /* 'Ante meridiem'/'Post meridiem' indicator. */
            case 'p':

                assert(0 <= tm->tm_hour && tm->tm_hour <= 23);

                if (tm->tm_hour < 12)
                    str = locale_name(locale, AM_STR, "AM");
                else
                    str = locale_name(locale, PM_STR, "PM");

                store_string_via_hook(str, -1, hook);
                break;

                /* 12 hour clock time (C99). */
            case 'r':

                format_date(locale, "%I:%M:%S %p", tm, hook);
                break;

                /* Locale-specific time (C99). */
            case 'R':

                format_date(locale, "%H:%M", tm, hook);
                break;

                /* Seconds ("00"-"59"). */
            case 'S':

                assert(0 <= tm->tm_sec && tm->tm_sec <= 59);

                __number_to_string((unsigned int) tm->tm_sec, buffer, sizeof(buffer), 2);
                store_string_via_hook(buffer, 2, hook);
                break;

                /* Horizontal tabulator character (C99). */
            case 't':

                store_string_via_hook("\t", 1, hook);
                break;

                /* ISO 8601 time format ("23:59:59"; C99). */
            case 'T':

                format_date(locale, "%H:%M:%S", tm, hook);
                break;

                /* ISO 8601 week day number ("1"-"7"; 1 is Monday; C99). */
            case 'u':

                assert(0 <= tm->tm_wday && tm->tm_wday <= 6);

                __number_to_string((unsigned int) (tm->tm_wday > 0 ? tm->tm_wday : 7), buffer, sizeof(buffer), 0);
                store_string_via_hook(buffer, 1, hook);
                break;

                /* Week number of the year; first week is the one that contains
                     * the first Sunday of the year ("00"-"53").
                     */
            case 'U':

                __number_to_string((tm->tm_yday + 7 - tm->tm_wday) / 7, buffer, sizeof(buffer), 2);
                store_string_via_hook(buffer, 2, hook);
                break;

                /* ISO 8601 week number ("01"-"53"; C99). */
            case 'V':

                assert(1 <= tm->tm_mday && tm->tm_mday <= 31);
                assert(0 <= tm->tm_mon && tm->tm_mon <= 11);

                iso8601_calendar_week_and_year(tm->tm_mday, tm->tm_mon + 1, tm->tm_year + 1900, &week_number, NULL);
                __number_to_string(week_number, buffer, sizeof(buffer), 2);
                store_string_via_hook(buffer, 2, hook);
                break;

                /* Week day ("0"-"6"). */
            case 'w':

                assert(0 <= tm->tm_wday && tm->tm_wday <= 6);

                __number_to_string((unsigned int) tm->tm_wday, buffer, sizeof(buffer), 0);
                store_string_via_hook(buffer, 1, hook);
                break;

                /* Week number of the year; first week is the one that contains
                     * the first Monday of the year ("00"-"53").
                     */
            case 'W':

                __number_to_string((tm->tm_yday + 7 - ((tm->tm_wday + 6) % 7)) / 7, buffer, sizeof(buffer), 2);
                store_string_via_hook(buffer, 2, hook);
                break;

                /* Locale-specific date ("%m/%d/%y"). */
            case 'x':

                format_date(locale, "%m/%d/%y", tm, hook);
                break;

                /* Locale-specific time ("%T"). */
            case 'X':

                format_date(locale, "%T", tm, hook);
                break;

                /* The last two digits of the year ("00"-"99"). */
            case 'y':

                year_number = (int) ((1900LL + tm->tm_year) % 100);
                if (year_number < 0)
                    year_number = -year_number;

                __number_to_string((unsigned int) year_number, buffer, sizeof(buffer), 2);
                store_string_via_hook(buffer, 2, hook);
                break;

                /* The year, with its sign before year 0 ("2026", "-1"). */
            case 'Y':

                store_signed_number_via_hook(1900LL + tm->tm_year, 1, hook);
                break;

                /* ISO 8601 offset of time zone from UTC (C99). */
            case 'z':

                /* The offset from UTC, east positive, as +hhmm (tm_gmtoff
                   is in seconds east of UTC). */
                {
                    long east = tm->tm_gmtoff / 60;

                    store_string_via_hook(east < 0 ? "-" : "+", 1, hook);
                    if (east < 0)
                        east = -east;
                    __number_to_string((unsigned int) ((east / 60) * 100 + east % 60), buffer, sizeof(buffer), 4);
                    store_string_via_hook(buffer, -1, hook);
                }

                break;

                /* Time zone name. */
            case 'Z':

                if (tm->tm_zone != NULL && tm->tm_zone[0] != '\0')
                    store_string_via_hook(tm->tm_zone, -1, hook);
                else
                    store_string_via_hook("GMT", 3, hook);

                break;

                /* A '%' character. */
            case '%':

                store_string_via_hook(&c, 1, hook);
                break;

                /* A conversion this function does not know (a flag, a
                   field width, an extension of another C library) is
                   copied as written, '%' included, as glibc, musl and
                   the BSDs do: programs test for an extension by checking
                   whether "%4Y", say, comes back unchanged. */
            default:

                store_string_via_hook(conversion, format - conversion, hook);
                break;
        }
    }
}

/* The DateStamp of the date and time in TM, taken as they are: no time zone
   comes into it. FALSE if a field is out of its range, or the year is one
   that this does not leave to FormatDate(): the days of a DateStamp count
   from 1 January 1978. */
static BOOL
tm_to_datestamp(const struct tm *tm, struct DateStamp *ds) {
    if (tm->tm_year < 78 || tm->tm_year > 137 ||
        tm->tm_mon < 0 || tm->tm_mon > 11 || tm->tm_mday < 1 || tm->tm_mday > 31 ||
        tm->tm_hour < 0 || tm->tm_hour > 23 || tm->tm_min < 0 || tm->tm_min > 59 ||
        tm->tm_sec < 0 || tm->tm_sec > 59)
        return FALSE;

    ds->ds_Days = __calculate_days_per_date(tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday) -
                  __calculate_days_per_date(1978, 1, 1);
    ds->ds_Minute = 60 * tm->tm_hour + tm->tm_min;
    ds->ds_Tick = tm->tm_sec * TICKS_PER_SECOND;

    return TRUE;
}

size_t
strftime(char *s, size_t maxsize, const char *format, const struct tm *tm) {
    size_t result = 0;
    struct _clib4 *__clib4 = __CLIB4;
    DECLARE_LOCALEBASE_R(__clib4);

    ENTER();

    SHOWPOINTER(s);
    SHOWVALUE(maxsize);
    SHOWSTRING(format);
    SHOWPOINTER(tm);

    assert(s != NULL && format != NULL && tm != NULL);
    assert((int) maxsize >= 0);

    if (s == NULL || format == NULL || tm == NULL) {
        SHOWMSG("invalid parameters");

        __set_errno_r(__clib4, EFAULT);
        goto out;
    }

    if (maxsize > 0) {
        struct format_hook_data data;
        struct Hook hook;
        struct Locale *locale;
        struct DateStamp ds;
        BOOL use_locale = FALSE;

        data.len = 0;
        data.buffer = s;
        data.max_size = maxsize - 1;

        memset(&hook, 0, sizeof(hook));
        hook.h_Entry = (HOOKFUNC) format_hook_function;
        hook.h_Data = &data;

        __locale_lock(__clib4);

        /* Try to use the locale.library date/time conversion function. */
        locale = __clib4->__locale_table[LC_TIME];
        if (locale != NULL) {
            use_locale = tm_to_datestamp(tm, &ds);
            if (!use_locale && tm->tm_year >= 78 && tm->tm_year <= 137) {
                /* Fields out of their range: mktime() works out the date they
                   stand for. Not for other years: mktime() may not be able to
                   give their dates. */
                struct tm tm_copy = (*tm);

                if (mktime(&tm_copy) != (time_t) -1)
                    use_locale = tm_to_datestamp(&tm_copy, &ds);
            }
        }

        if (use_locale) {
            assert(LocaleBase != NULL);

            FormatDate(locale, (STRPTR) format, &ds, &hook);
        } else {
            /* No locale, or a date FormatDate() cannot be given */
            struct tm copy_tm;

            /* Fill in the week day if it's not in proper range. */
            if (tm->tm_wday < 0 || tm->tm_wday > 6) {
                /* We use a peculiar algorithm rather than falling back onto
                   mktime() here in order to avoid trouble with skewed results
                   owing to time zone influence. */
                copy_tm = (*tm);
                copy_tm.tm_wday = __calculate_weekday(tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday);

                tm = &copy_tm;
            }

            format_date(locale, format, tm, &hook);
        }

        __locale_unlock(__clib4);

        (*data.buffer) = '\0';

        SHOWSTRING(s);

        result = data.len;
    }

out:

    RETURN(result);
    return (result);
}
