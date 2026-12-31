/*
 * $Id: stat_headers.h,v 1.7 2006-11-13 09:25:28 clib4devs Exp $
*/

#ifndef _STAT_HEADERS_H
#define _STAT_HEADERS_H

/****************************************************************************/

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

/****************************************************************************/

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

/****************************************************************************/

extern void __convert_file_info_to_stat(const struct MsgPort *file_system, const struct ExamineData *fib, struct stat *st);
extern void __stat_fallback_ino(struct stat *st, BPTR lock, BPTR file);
/* The number of the soft link 'name' (an AmigaDOS name), 0 if not known */
extern ino_t __soft_link_ino(const char *name);
extern BOOL __examine_device_name(const char *name, LONG lock_error, struct ExamineData *exd);
extern BPTR __lock(const char *name, const int mode, int *link_length, char *real_name, size_t real_name_size);
extern BOOL __is_soft_link(const char *name);
extern BOOL __names_soft_link(const char *name);

/****************************************************************************/

#endif /* _STAT_HEADERS_H */
