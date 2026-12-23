#ifndef _SOCKET_HEADERS_H
#include "../socket/socket_headers.h"
#endif /* _SOCKET_HEADERS_H */

#ifndef _STRING_HEADERS_H
#include "string_headers.h"
#endif /* _STRING_HEADERS_H */

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

#include "lookup.h"

#include <ctype.h>
#include <limits.h>
#include <stdlib.h>
#include <net/if.h>

/* An address written as such: IPv4 (as inet_aton() reads it) or IPv6 (as
 * inet_pton() reads it, with an optional "%scope", a number or an interface
 * name). Returns 1 with the address in buf[0]; 0 when name is no address,
 * so that the caller goes on to look it up as a host name; EAI_NONAME for
 * an address of the other family than 'family' asks for (AF_INET or
 * AF_INET6; AF_UNSPEC takes either), so a 4-byte address never stands for
 * a 16-byte one and is not looked up as a name either, or for a scope that
 * does not exist. */
int
__lookup_ipliteral(struct address buf[static 1], const char *name, int family) {
    struct in_addr a4;
    struct in6_addr a6;
    char tmp[64];
    const char *p;
    char *z;
    unsigned long long scopeid = 0;

    if (inet_aton(name, &a4) > 0) {
        if (family == AF_INET6) /* wrong family */
            return EAI_NONAME;
        memcpy(&buf[0].addr, &a4, sizeof a4);
        buf[0].family = AF_INET;
        buf[0].scopeid = 0;
        return 1;
    }

    p = strchr(name, '%');
    if (p != NULL) {
        if ((size_t) (p - name) >= sizeof(tmp))
            return 0;
        memcpy(tmp, name, p - name);
        tmp[p - name] = '\0';
        name = tmp;
    }

    if (inet_pton(AF_INET6, name, &a6) <= 0)
        return 0;
    if (family == AF_INET) /* wrong family */
        return EAI_NONAME;
    memcpy(&buf[0].addr, &a6, sizeof a6);
    buf[0].family = AF_INET6;

    if (p != NULL) {
        if (isdigit((unsigned char) p[1]))
            scopeid = strtoull(p + 1, &z, 10);
        else
            z = (char *) p - 1;
        if (*z != '\0') {
            /* A scope by interface name only makes sense for a link-local
               address (fe80::/10 or ff02::/16) */
            if (!IN6_IS_ADDR_LINKLOCAL(&a6) && !IN6_IS_ADDR_MC_LINKLOCAL(&a6))
                return EAI_NONAME;
            scopeid = if_nametoindex(p + 1);
            if (scopeid == 0)
                return EAI_NONAME;
        }
        if (scopeid > UINT_MAX)
            return EAI_NONAME;
    }
    buf[0].scopeid = (unsigned) scopeid;

    return 1;
}
