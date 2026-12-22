/*
 * $Id: socket_getaddrinfo.c,v 1.0 2021-01-13 10:41:15 clib4devs Exp $
*/

#ifndef _SOCKET_HEADERS_H
#include "socket_headers.h"
#endif /* _SOCKET_HEADERS_H */

#include "../resolv/lookup.h"

/* One result: its addrinfo and the address it points to, in one block that
   freeaddrinfo() frees with the addrinfo. */
struct ai_node {
    struct addrinfo ai;
    union {
        struct sockaddr_in sin;
        struct sockaddr_in6 sin6;
    } sa;
};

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

/* The port (host byte order) of a service the TCP/IP stack's own database
   knows, for a name the services file does not have. */
static BOOL
stack_service(const char *name, const char *proto, int *port) {
    struct _clib4 *__clib4 = __CLIB4;
    struct servent *se;
    BOOL found = FALSE;

    if (!__ensure_socket_library(__clib4))
        return FALSE;

    /* The stack's result lives in the shared library base: read the port
       before another thread's lookup can replace it. */
    if (__clib4->socket_lock != NULL)
        ObtainSemaphore(__clib4->socket_lock);
    se = __getservbyname((char *) name, (char *) proto);
    if (se != NULL) {
        *port = ntohs(se->s_port);
        found = TRUE;
    }
    if (__clib4->socket_lock != NULL)
        ReleaseSemaphore(__clib4->socket_lock);

    return found;
}

/* Translate name of a service location and/or a service name to set of socket addresses.
 *
 * The list holds one result for each address of the host and each socket
 * type the service is for: with ai_socktype 0 in the hints, a SOCK_STREAM
 * (TCP) and a SOCK_DGRAM (UDP) result for every address, so that each can
 * be given to socket() as it is.
 *
 * The TCP/IP stack speaks IPv4 only. With AF_UNSPEC a host name gives its
 * IPv4 addresses; an IPv6 address written as such is still converted, and
 * AF_INET6 (with AI_V4MAPPED and AI_ALL as POSIX describes them) asks for
 * IPv6 results. AI_ADDRCONFIG leaves out IPv6 results, as no IPv6 address
 * is configured. */
int
getaddrinfo(const char *nodename, const char *servname, const struct addrinfo *hints, struct addrinfo **res) {
    struct service ports[MAXSERVS];
    struct address addrs[MAXADDRS];
    char canon[256];
    int family = AF_UNSPEC, flags = 0, socktype = 0, protocol = 0;
    int nservs, naddrs, i, j;
    struct addrinfo *head = NULL, **tail = &head;

    if (hints != NULL) {
        family = hints->ai_family;
        flags = hints->ai_flags;
        socktype = hints->ai_socktype;
        protocol = hints->ai_protocol;
    }

    if (flags & ~(AI_CANONNAME | AI_PASSIVE | AI_ADDRCONFIG | AI_NUMERICSERV | AI_NUMERICHOST | AI_V4MAPPED | AI_ALL))
        return EAI_BADFLAGS;

    if (!validate_family(family))
        return EAI_FAMILY;

    if (socktype != 0 && socktype != SOCK_STREAM && socktype != SOCK_DGRAM)
        /* FIXME: Support other socktype. */
        return EAI_SOCKTYPE;

    /* Host and service cannot both be absent */
    if (nodename == NULL && servname == NULL)
        return EAI_NONAME;

    /* The service: a port number, or a name from the services file or the
       stack's database. No service is port 0. */
    nservs = __lookup_serv(ports, servname, protocol, socktype, flags);
    if (nservs == EAI_SERVICE && servname != NULL && *servname != '\0' && !(flags & AI_NUMERICSERV) &&
        (protocol == 0 || protocol == IPPROTO_TCP || protocol == IPPROTO_UDP)) {
        int port, n = 0;

        /* One result for each protocol the stack knows the service for, of
           those the hints allow: a service that exists for UDP only gives
           no TCP result. */
        if (socktype != SOCK_DGRAM && protocol != IPPROTO_UDP && stack_service(servname, "tcp", &port)) {
            ports[n].port = port;
            ports[n].proto = IPPROTO_TCP;
            ports[n++].socktype = SOCK_STREAM;
        }
        if (socktype != SOCK_STREAM && protocol != IPPROTO_TCP && stack_service(servname, "udp", &port)) {
            ports[n].port = port;
            ports[n].proto = IPPROTO_UDP;
            ports[n++].socktype = SOCK_DGRAM;
        }
        if (n > 0)
            nservs = n;
    }
    if (nservs < 0)
        return nservs;
    if (nservs == 0)
        return EAI_SERVICE;

    /* The host: with no name, the wildcard address for AI_PASSIVE (to bind
       to) and the loopback address otherwise (to connect to). */
    if (family == AF_UNSPEC) {
        if (nodename == NULL) {
            naddrs = __lookup_name(addrs, canon, NULL, AF_INET, flags);
        } else {
            /* An address written as such, of either family */
            naddrs = __lookup_name(addrs, canon, nodename, AF_UNSPEC, flags | AI_NUMERICHOST);
            if (naddrs == EAI_NONAME && !(flags & AI_NUMERICHOST))
                naddrs = __lookup_name(addrs, canon, nodename, AF_INET, flags);
        }
    } else {
        naddrs = __lookup_name(addrs, canon, nodename, family, flags);
    }
    if (naddrs < 0)
        return naddrs;

    if (flags & AI_ADDRCONFIG) {
        for (i = j = 0; i < naddrs; i++)
            if (addrs[i].family != AF_INET6)
                addrs[j++] = addrs[i];
        naddrs = j;
    }
    if (naddrs == 0)
        return EAI_NONAME;

    for (i = 0; i < naddrs; i++) {
        for (j = 0; j < nservs; j++) {
            struct ai_node *n = calloc(1, sizeof(*n));

            if (n == NULL) {
                freeaddrinfo(head);
                return EAI_MEMORY;
            }

            n->ai.ai_family = addrs[i].family;
            n->ai.ai_socktype = ports[j].socktype;
            n->ai.ai_protocol = ports[j].proto;
            n->ai.ai_addr = (struct sockaddr *) &n->sa;

            if (addrs[i].family == AF_INET) {
                n->sa.sin.sin_len = sizeof(n->sa.sin);
                n->sa.sin.sin_family = AF_INET;
                n->sa.sin.sin_port = htons(ports[j].port);
                memcpy(&n->sa.sin.sin_addr, addrs[i].addr, 4);
                n->ai.ai_addrlen = sizeof(n->sa.sin);
            } else {
                n->sa.sin6.sin6_len = sizeof(n->sa.sin6);
                n->sa.sin6.sin6_family = AF_INET6;
                n->sa.sin6.sin6_port = htons(ports[j].port);
                n->sa.sin6.sin6_scope_id = addrs[i].scopeid;
                memcpy(&n->sa.sin6.sin6_addr, addrs[i].addr, 16);
                n->ai.ai_addrlen = sizeof(n->sa.sin6);
            }

            *tail = &n->ai;
            tail = &n->ai.ai_next;
        }
    }

    /* The canonical name goes with the first result only */
    if (flags & AI_CANONNAME) {
        const char *cn = (canon[0] != '\0') ? canon : nodename;

        if (cn != NULL) {
            head->ai_canonname = strdup(cn);
            if (head->ai_canonname == NULL) {
                freeaddrinfo(head);
                return EAI_MEMORY;
            }
        }
    }

    *res = head;

    return 0;
}
