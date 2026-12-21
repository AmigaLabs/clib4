/*
 * $Id: time_converttime.c,v 2.1 2026-10-28 12:04:27 clib4devs Exp $
*/

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

#ifndef _LOCALE_HEADERS_H
#include "locale_headers.h"
#endif /* _LOCALE_HEADERS_H */

/* Seconds from the start of the year SECONDS (AmigaOS seconds, which are
 * negative before 1978) falls in. */
static long long
__year_position(long long seconds) {
    struct tm tm;

    if (__secs_to_tm(seconds + UNIX_TIME_OFFSET, &tm) < 0)
        return 0;
    return 86400LL * tm.tm_yday + 3600 * tm.tm_hour + 60 * tm.tm_min + tm.tm_sec;
}

/*
 * The offset of local time from UTC, in seconds west, at the time SECONDS
 * (AmigaOS seconds): UTC time when IS_UTC, local standard time otherwise.
 * ISDST, when not NULL and not negative, says whether the local time is in
 * summer time (mktime's tm_isdst); the answer goes back through it and the
 * zone name through ZONE.
 *
 * The offsets and the summer time rule come from timezone.library: the
 * standard and summer offsets and this year's DST start and end. A time of
 * another year is placed by its position in its year, as the rule moves only a
 * few days from one year to the next. Without timezone.library the TZ variable
 * (tzset) and then the locale's GMT offset give a fixed offset.
 */
LONG
__time_offset(struct _clib4 *__clib4, long long seconds, BOOL is_utc, int *isdst, const char **zone) {
    DECLARE_TIMEZONEBASE_R(__clib4);
    int32 std_ofs = 0, dst_ofs = 0;
    uint32 start = 0, end = 0;
    LONG offset;
    int in_dst = 0;

    if (ITimezone != NULL) {
        GetTimezoneAttrs(NULL,
                         TZA_UTCOffsetSTD, &std_ofs,
                         TZA_UTCOffsetDST, &dst_ofs,
                         TZA_DSTStart, &start,
                         TZA_DSTEnd, &end,
                         TAG_DONE);

        if (std_ofs != dst_ofs && start != end) {
            /* The rule is in local standard time (start) and summer time (end):
               compare in standard time, with the end moved back by the shift. */
            long long local = is_utc ? seconds - 60 * std_ofs : seconds;
            long long pos = __year_position(local);
            long long spos = __year_position(start);
            long long epos = __year_position(end) - 60 * (std_ofs - dst_ofs);

            if (isdst != NULL && *isdst >= 0 && !is_utc)
                in_dst = *isdst > 0;
            else if (spos < epos)
                in_dst = pos >= spos && pos < epos;
            else
                in_dst = pos >= spos || pos < epos;
        }

        offset = 60 * (in_dst ? dst_ofs : std_ofs);
        if (zone != NULL)
            *zone = __clib4->__tzname[in_dst ? 1 : 0];
    }
    else if (__clib4->isTZSet) {
        offset = __clib4->__timezone;
        if (zone != NULL)
            *zone = __clib4->__tzname[0];
    }
    else {
        __locale_lock(__clib4);
        offset = __clib4->__default_locale != NULL ? 60 * __clib4->__default_locale->loc_GMTOffset : 0;
        __locale_unlock(__clib4);
        if (zone != NULL)
            *zone = __clib4->__tzname[0];
    }

    if (isdst != NULL)
        *isdst = in_dst;
    return offset;
}

/*
 * The broken-down time of SECONDS (UTC, Unix seconds) at GMT_OFFSET seconds
 * west of UTC. The caller sets tm_isdst, tm_zone and tm_gmtoff; here they are
 * left as for UTC. Any time_t works, before 1970 too: the calendar is worked
 * out here rather than by utility.library, whose dates begin in 1978.
 * Returns NULL with errno EOVERFLOW if the year does not fit in tm_year.
 */
struct tm *
__convert_time(struct _clib4 *__clib4, time_t seconds, LONG gmt_offset, struct tm *tm) {
    struct tm *result = NULL;

    ENTER();

    if (__secs_to_tm((long long) seconds - gmt_offset, tm) < 0) {
        __set_errno_r(__clib4, EOVERFLOW);
        goto out;
    }

    tm->tm_isdst = 0;
    tm->tm_zone = "GMT";
    tm->tm_gmtoff = 0;

    result = tm;

out:

    RETURN(result);
    return (result);
}
