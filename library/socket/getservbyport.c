/*
 * $Id: socket_getservbyport.c,v 1.5 2022-08-09 12:04:24 clib4devs Exp $
*/

#ifndef _SOCKET_HEADERS_H
#include "socket_headers.h"
#endif /* _SOCKET_HEADERS_H */

struct servent *
getservbyport(int port, const char *proto) {
    struct _clib4 *__clib4 = __CLIB4;
    _Static_assert(sizeof(struct servent) <= sizeof(__clib4->__servbyport), "struct servent");
    struct servent *res;
    if (getservbyport_r(port, proto, (struct servent *) __clib4->__servbyport, (void *) __clib4->__servbyport_aliases,
                        sizeof(__clib4->__servbyport_aliases), &res)) {
        /* if getservbyport_r has no results try to fall back to Roadshow __getservbyport
         * because Roadshow doesn't create any file in DEVS:Internet that can be used
         * by clib4 if DHCP is enabled
         */
        if (proto == NULL) {
            __set_errno(EFAULT);
            return NULL;
        }
        else if (__ensure_socket_library(__clib4))
            return __getservbyport(port, (char *) proto);
        else
            return NULL;
    }
    return res;
}
