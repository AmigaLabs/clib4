/*
 * $Id: socket_ether_aton.c,v 1.0 2023-06-10 12:04:24 clib4devs Exp $
*/

#ifndef _SOCKET_HEADERS_H
#include "socket_headers.h"
#endif /* _SOCKET_HEADERS_H */

struct ether_addr *
ether_aton(const char *x) {
    struct _clib4 *__clib4 = __CLIB4;
    _Static_assert(sizeof(struct ether_addr) <= sizeof(__clib4->__ether_aton_buf), "struct ether_addr");
    return ether_aton_r(x, (struct ether_addr *) __clib4->__ether_aton_buf);
}