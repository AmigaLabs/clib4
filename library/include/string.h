/*
 * $Id: string.h,v 1.12 2006-09-17 17:36:42 clib4devs Exp $
*/

#ifndef _STRING_H
#define _STRING_H

#ifndef _STDDEF_H
#include <stddef.h>
#endif /* _STDDEF_H */

#include <features.h>

__BEGIN_DECLS

extern char *strerror(int error_number);
extern char *strcat(char *dest, const char *src);
extern char *strncat(char *dest, const char *src, size_t n);
extern int strcmp(const char *s1, const char * s2);
extern int strncmp(const char *s1, const char *s2, size_t n);
extern char *strcpy(char *dest, const char *src);
extern char *strncpy(char *dest, const char *src, size_t n);
extern size_t strnlen(const char *s, size_t maxlen);
extern size_t strlen(const char *s);
extern char *strchr(const char *s, int c);
extern char *strrchr(const char *s, int c);
extern size_t strspn(const char *s, const char *set);
extern size_t strcspn(const char *s, const char *set);
extern char *strpbrk(const char *s, const char *set);
extern char *strtok(char *str, const char *set);
extern char *strstr(const char *src, const char *sub);
extern char *strnstr(const char *src, const char *sub, size_t len);
extern char *strsep(char ** src, const char *delim);
extern char *stpcpy(char *dest, const char *src);
extern char *stpncpy(char *dest, const char *src, size_t len);

// Used for AROS compatibility
extern size_t stccpy (char * dest, const char * src, size_t n);

extern int strcoll(const char *s1, const char *s2);
extern size_t strxfrm(char *dest, const char *src, size_t len);

extern void *memmove(void *dest, const void * src, size_t len);
extern void *memchr(const void * ptr, int val, size_t len);
extern int memcmp(const void *ptr1, const void *ptr2, size_t len);
extern void *memcpy(void *dest, const void *src, size_t len);
extern void *memset(void *ptr, int val, size_t len);

#ifndef _STRINGS_H
#include <strings.h>
#endif /* _STRINGS_H */

/****************************************************************************/

extern int strerror_r(int error,char * buffer,size_t buffer_size);

/****************************************************************************/

extern char *strdup(const char *s);
extern char *strndup(const char *str, size_t max);

/****************************************************************************/

extern void bcopy(const void *from,void *to,size_t len);
extern void bzero(void *m,size_t len);
extern void explicit_bzero(void *m, size_t len);
extern int bcmp(const void *a,const void *b,size_t len);

/****************************************************************************/

extern size_t strlcpy(char *dst, const char *src, size_t siz);
extern size_t strlcat(char *dst, const char *src, size_t siz);

/****************************************************************************/

extern char *strtok_r(char *str, const char *separator_set,char ** state_ptr);
extern char *strsignal(int);

/****************************************************************************/
#ifndef __STRICT_ANSI__
extern void *memccpy(void *dst0, const void *src0, int endchar0, size_t len0);
extern char *index(const char *s, int c);
extern char *rindex(const char *s, int c);
#endif

/* These function names are used on Windows and perhaps other systems.  */
#ifndef strcmpi
#define strcmpi strcasecmp
#endif
#ifndef stricmp
#define stricmp strcasecmp
#endif
#ifndef strncmpi
#define strncmpi strncasecmp
#endif
#ifndef strnicmp
#define strnicmp strncasecmp
#endif

#ifdef _GNU_SOURCE
#define	strdupa(x)	strcpy(alloca(strlen(x)+1),x)
extern int strverscmp(const char *s1, const char *s2);
extern char *strchrnul(const char *s, int c_in);
extern char *strcasestr(const char *haystack, const char *needle);
extern void *memmem(const void *h0, size_t k, const void *n0, size_t l);
extern void *memrchr(const void *s, int c, size_t n);
extern void *mempcpy(void *dst0, const void *src0, size_t len0);
#endif

#if __USE_FORTIFY_LEVEL > 0
#include <sys/fortify.h>
#ifdef __fortify_function
__fortify_function void *memcpy(void *__dest, const void *__src, size_t __n) {
    return __builtin___memcpy_chk(__dest, __src, __n, __fortify_room(__dest));
}
__fortify_function void *memmove(void *__dest, const void *__src, size_t __n) {
    return __builtin___memmove_chk(__dest, __src, __n, __fortify_room(__dest));
}
__fortify_function void *memset(void *__dest, int __c, size_t __n) {
    return __builtin___memset_chk(__dest, __c, __n, __fortify_room(__dest));
}
__fortify_function char *strcpy(char *__dest, const char *__src) {
    return __builtin___strcpy_chk(__dest, __src, __fortify_string_room(__dest));
}
__fortify_function char *stpcpy(char *__dest, const char *__src) {
    return __builtin___stpcpy_chk(__dest, __src, __fortify_string_room(__dest));
}
__fortify_function char *strcat(char *__dest, const char *__src) {
    return __builtin___strcat_chk(__dest, __src, __fortify_string_room(__dest));
}
__fortify_function char *strncpy(char *__dest, const char *__src, size_t __n) {
    return __builtin___strncpy_chk(__dest, __src, __n, __fortify_string_room(__dest));
}
__fortify_function char *stpncpy(char *__dest, const char *__src, size_t __n) {
    return __builtin___stpncpy_chk(__dest, __src, __n, __fortify_string_room(__dest));
}
__fortify_function char *strncat(char *__dest, const char *__src, size_t __n) {
    return __builtin___strncat_chk(__dest, __src, __n, __fortify_string_room(__dest));
}
#ifdef _GNU_SOURCE
__fortify_function void *mempcpy(void *__dest, const void *__src, size_t __n) {
    return __builtin___mempcpy_chk(__dest, __src, __n, __fortify_room(__dest));
}
#endif
__fortify_function void bcopy(const void *__src, void *__dest, size_t __n) {
    (void) __builtin___memmove_chk(__dest, __src, __n, __fortify_room(__dest));
}
__fortify_function void bzero(void *__dest, size_t __n) {
    (void) __builtin___memset_chk(__dest, 0, __n, __fortify_room(__dest));
}
#endif /* __fortify_function */
#endif /* __USE_FORTIFY_LEVEL */

__END_DECLS

#endif /* _STRING_H */
