/*
 * $Id: debug_report.h,v 1.0 2026-12-31 00:00:00 clib4devs Exp $
 *
 * For the library's own reports about errors in a program: they go to the
 * error output and to the serial port, and need neither stdio nor malloc().
 */

#ifndef _DEBUG_REPORT_H
#define _DEBUG_REPORT_H

/* One line or a part of it, at most 400 characters. */
extern void __report(const char *format, ...) __attribute__((format(printf, 1, 2)));
/* A line for each caller, with what is known about it: its function, its file and line. Ends at a NULL. Of the library's
 * functions at the start only the one that the program called is named. */
extern void __report_callers(void *const *callers, int count);
/* The return addresses on the calling task's stack, this function's own caller first; the rest is NULL. */
extern void __get_callers(void **callers, int count) __attribute__((noinline));

#endif /* _DEBUG_REPORT_H */
