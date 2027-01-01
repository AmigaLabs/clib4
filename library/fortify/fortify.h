/*
 * $Id: fortify.h,v 1.0 2026-12-31 12:00:00 clib4devs Exp $
 *
 * The functions behind _FORTIFY_SOURCE. They have the names and arguments
 * that GCC uses for its __builtin___*_chk() functions, and those of the GNU C
 * library for the rest. ROOM is the size of the buffer, or (size_t) -1 if the
 * compiler does not know it: then nothing is checked. FLAG is not used.
 *
 * They are linked into the program itself, so all of them may call the
 * library only by functions that it already had.
 */
#ifndef _FORTIFY_H
#define _FORTIFY_H

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/types.h>
#include <sys/socket.h>

extern void __chk_fail(void) __attribute__((noreturn));

extern void *__memcpy_chk(void *dest, const void *src, size_t n, size_t room);
extern void *__memmove_chk(void *dest, const void *src, size_t n, size_t room);
extern void *__mempcpy_chk(void *dest, const void *src, size_t n, size_t room);
extern void *__memset_chk(void *dest, int c, size_t n, size_t room);
extern char *__strcpy_chk(char *dest, const char *src, size_t room);
extern char *__stpcpy_chk(char *dest, const char *src, size_t room);
extern char *__strncpy_chk(char *dest, const char *src, size_t n, size_t room);
extern char *__stpncpy_chk(char *dest, const char *src, size_t n, size_t room);
extern char *__strcat_chk(char *dest, const char *src, size_t room);
extern char *__strncat_chk(char *dest, const char *src, size_t n, size_t room);

extern int __sprintf_chk(char *s, int flag, size_t room, const char *format, ...);
extern int __snprintf_chk(char *s, size_t n, int flag, size_t room, const char *format, ...);
extern int __vsprintf_chk(char *s, int flag, size_t room, const char *format, va_list arg);
extern int __vsnprintf_chk(char *s, size_t n, int flag, size_t room, const char *format, va_list arg);
extern int __printf_chk(int flag, const char *format, ...);
extern int __fprintf_chk(FILE *stream, int flag, const char *format, ...);
extern int __vprintf_chk(int flag, const char *format, va_list arg);
extern int __vfprintf_chk(FILE *stream, int flag, const char *format, va_list arg);

extern char *__fgets_chk(char *s, size_t room, int n, FILE *stream);
extern size_t __fread_chk(void *s, size_t room, size_t size, size_t count, FILE *stream);
extern ssize_t __read_chk(int fd, void *buffer, size_t n, size_t room);
extern ssize_t __recv_chk(int fd, void *buffer, size_t n, size_t room, int flags);
extern ssize_t __recvfrom_chk(int fd, void *buffer, size_t n, size_t room, int flags, struct sockaddr *address, socklen_t *length);
extern char *__getcwd_chk(char *buffer, size_t n, size_t room);

#endif /* _FORTIFY_H */
