/*
 * $Id: socket_getaddrinfo.c,v 1.0 2021-01-13 10:41:15 clib4devs Exp $
*/

#ifndef _SOCKET_HEADERS_H
#include "socket_headers.h"
#endif /* _SOCKET_HEADERS_H */

static inline bool
validate_family(int family) {
    if (family == PF_INET)
        return TRUE;
    if (family == PF_INET6)
        return TRUE;
    if (family == PF_UNSPEC)
        return TRUE;
    return FALSE;
}

/* A service given as a decimal number is the port itself: there is nothing
   to look up. */
static inline bool
is_port_number(const char *s) {
    if (*s == '\0')
        return FALSE;
    for (; *s; s++)
        if (*s < '0' || *s > '9')
            return FALSE;
    return TRUE;
}

/* Translate name of a service location and/or a service name to set of socket addresses. */
int
getaddrinfo(const char *nodename, const char *servname, const struct addrinfo *hints, struct addrinfo **res) {
    struct addrinfo *tmp;
    int port = 0;
    struct hostent *he;
    void *storage;
    size_t size;

    struct v6_pair {
        struct addrinfo addrinfo;
        struct sockaddr_in6 sockaddr_in6;
    };
    struct v4_pair {
        struct addrinfo addrinfo;
        struct sockaddr_in sockaddr_in;
    };

    if (hints && (hints->ai_flags & ~(AI_CANONNAME | AI_PASSIVE | AI_ADDRCONFIG | AI_NUMERICSERV | AI_NUMERICHOST)))
        /* FIXME: Support more flags. */
        return EAI_BADFLAGS;

    /* A numeric host is an address as it is written, never a name to look up. */
    if (hints && (hints->ai_flags & AI_NUMERICHOST) && nodename) {
        unsigned char addr[sizeof(struct in6_addr)];
        if (inet_pton(AF_INET, nodename, addr) != 1 && inet_pton(AF_INET6, nodename, addr) != 1)
            return EAI_NONAME;
    }

    if (hints && !validate_family(hints->ai_family))
        return EAI_FAMILY;

    if (hints && hints->ai_socktype != 0 &&
        hints->ai_socktype != SOCK_STREAM && hints->ai_socktype != SOCK_DGRAM)
        /* FIXME: Support other socktype. */
        return EAI_SOCKTYPE; /* FIXME: Better return code? */

    if (!nodename) {
        if (!(hints->ai_flags & AI_PASSIVE))
            return EAI_NONAME;

        if (hints->ai_flags & AI_ADDRCONFIG)
            nodename = "0.0.0.0";
        else
            nodename = (hints->ai_family == AF_INET6) ? "::" : "0.0.0.0";
    }

    if (servname) {
        BOOL found = FALSE;
        const char *proto = (hints && hints->ai_socktype == SOCK_DGRAM) ? "udp" : "tcp";

        if ((hints == NULL || !(hints->ai_flags & AI_NUMERICSERV)) && !is_port_number(servname)) {
            struct servent se_buf;
            char se_strbuf[256] = {0};
            struct servent *se_res = NULL;
            if (getservbyname_r(servname, proto, &se_buf, se_strbuf, sizeof(se_strbuf), &se_res) == 0 && se_res != NULL) {
                port = se_res->s_port;
                found = TRUE;
            } else if (__ensure_socket_library(__CLIB4)) {
                /* The stack's result lives in the shared library base: read
                   the port before another thread's lookup can replace it. */
                struct _clib4 *__clib4 = __CLIB4;

                if (__clib4->socket_lock != NULL)
                    ObtainSemaphore(__clib4->socket_lock);
                se_res = __getservbyname((char *) servname, (char *) proto);
                if (se_res != NULL) {
                    port = se_res->s_port;
                    found = TRUE;
                }
                if (__clib4->socket_lock != NULL)
                    ReleaseSemaphore(__clib4->socket_lock);
            }
        }

        if (!found) {
            char *c;
            if (!(*servname >= '0' && *servname <= '9'))
                return EAI_NONAME;
            port = strtoul(servname, &c, 10);
            if (*c || port > 0xffff)
                return EAI_NONAME;
            port = htons(port);
        }
    }

    {
        struct hostent he_buf;
        char he_strbuf[4096] = {0};
        int he_errno;
        he = NULL;
        if (gethostbyname_r(nodename, &he_buf, he_strbuf, sizeof(he_strbuf), &he, &he_errno) != 0 || he == NULL || he->h_addr_list[0] == NULL)
            return EAI_NONAME;
    }

    switch (he->h_addrtype) {
        case PF_INET6:
            size = sizeof(struct v6_pair);
            break;
        case PF_INET:
            size = sizeof(struct v4_pair);
            break;

        default:
            return EAI_NODATA;
    }

    storage = calloc(1, size);
    if (!storage)
        return EAI_MEMORY;

    switch (he->h_addrtype) {
        case PF_INET6: {
                struct v6_pair *p = storage;
                struct sockaddr_in6 *sinp = &p->sockaddr_in6;
                tmp = &p->addrinfo;

                if (port)
                    sinp->sin6_port = port;

                if (he->h_length != sizeof(sinp->sin6_addr)) {
                    free(storage);
                    return EAI_SYSTEM; /* FIXME: Better return code?  Set errno? */
                }

                memcpy(&sinp->sin6_addr, he->h_addr_list[0], sizeof sinp->sin6_addr);

                tmp->ai_addr = (struct sockaddr *) sinp;
                tmp->ai_addrlen = sizeof *sinp;
            }
            break;
        case PF_INET: {
                struct v4_pair *p = (struct v4_pair *) storage;
                struct sockaddr_in *sinp = &p->sockaddr_in;
                tmp = &p->addrinfo;

                if (port)
                    sinp->sin_port = port;

                if (he->h_length != sizeof(sinp->sin_addr)) {
                    free(storage);
                    return EAI_SYSTEM; /* FIXME: Better return code?  Set errno? */
                }

                memcpy(&sinp->sin_addr, he->h_addr_list[0], sizeof sinp->sin_addr);

                tmp->ai_addr = (struct sockaddr *) sinp;
                tmp->ai_addrlen = sizeof *sinp;
            }
            break;

        default:
            free(storage);
            return EAI_NODATA;
    }

    if (hints && hints->ai_flags & AI_CANONNAME) {
        const char *cn;
        if (he->h_name)
            cn = (const char *) he->h_name;
        else
            cn = nodename;

        tmp->ai_canonname = strdup(cn);
        if (!tmp->ai_canonname) {
            free(storage);
            return EAI_MEMORY;
        }
    }

    tmp->ai_protocol = (hints) ? hints->ai_protocol : 0;
    tmp->ai_socktype = (hints) ? hints->ai_socktype : 0;
    tmp->ai_addr->sa_family = he->h_addrtype;
    tmp->ai_family = he->h_addrtype;

    /* FIXME: If more than one address, create linked list of addrinfo's. */

    *res = tmp;

    return 0;
}
