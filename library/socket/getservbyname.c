/*
 * $Id: socket_getservbyname.c,v 1.6 2025-01-10 12:04:24 clib4devs Exp $
*/

#ifndef _SOCKET_HEADERS_H
#include "socket_headers.h"
#endif /* _SOCKET_HEADERS_H */

struct servent *
getservbyname(const char *name, const char *proto) {
    struct _clib4 *__clib4 = __CLIB4;
    _Static_assert(sizeof(struct servent) <= sizeof(__clib4->__servbyname), "struct servent");
    struct servent *res;
    if (getservbyname_r(name, proto, (struct servent *) __clib4->__servbyname, (void *) __clib4->__servbyname_aliases,
                        sizeof(__clib4->__servbyname_aliases), &res)) {
        /* if getservbyname_r has no results try to fall back to Roadshow __getservbyname
         * because Roadshow doesn't create any file in DEVS:Internet that can be used
         * by clib4 if DHCP is enabled
         */
        if (name == NULL || proto == NULL) {
            __set_errno(EFAULT);
            return NULL;
        }
        else if (__ensure_socket_library(__clib4))
            return __getservbyname((char *) name, (char *) proto);
        else
            return NULL;
    }
    return res;
}
