/*
 * $Id: time_mktime.c,v 1.11 2015-06-26 11:22:00 clib4devs Exp $
*/

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

#ifndef _LOCALE_HEADERS_H
#include "locale_headers.h"
#endif /* _LOCALE_HEADERS_H */

time_t
mktime(struct tm *tm) {
    time_t result = (time_t) - 1;
    long long seconds;
    struct _clib4 *__clib4 = __CLIB4;

    ENTER();

    assert(tm != NULL);

    if (tm == NULL) {
        SHOWMSG("invalid tm parameter");

        __set_errno_r(__clib4, EFAULT);
        goto out;
    }

    /* The local time as Unix seconds, every field normalised (months beyond
       11, days beyond the month's end, negative values...); any year works,
       not only those of the AmigaOS calendar (1978 onwards). */
    seconds = __tm_to_secs(tm);

    /* The data in 'struct tm *tm' was given in local time. We need
       to convert the result into UTC, at the offset in force then
       (tm_isdst, when it is not negative, says whether it is summer time). */
    {
        int isdst = tm->tm_isdst;
        seconds += __time_offset(__clib4, seconds - UNIX_TIME_OFFSET, FALSE, &isdst, NULL);
    }

    /* POSIX: a time that time_t cannot hold is EOVERFLOW */
    if (seconds < LONG_MIN || seconds > LONG_MAX) {
        __set_errno_r(__clib4, EOVERFLOW);
        goto out;
    }

    result = (time_t) seconds;

    /* Finally, normalize the provided time and date information. */
    if (localtime_r(&result, tm) == NULL)
        result = (time_t) - 1;

out:

    RETURN(result);
    return (result);
}