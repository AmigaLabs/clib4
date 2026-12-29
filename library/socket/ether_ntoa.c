/*
 * $Id: socket_ether_ntoa.c,v 1.0 2023-06-10 12:04:24 clib4devs Exp $
*/

#ifndef _SOCKET_HEADERS_H
#include "socket_headers.h"
#endif /* _SOCKET_HEADERS_H */

char *
ether_ntoa(const struct ether_addr *p_a) {
    return ether_ntoa_r(p_a, __CLIB4->__ether_ntoa_buf);
}
