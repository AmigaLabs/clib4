/*
 * $Id: unistd_chk.c,v 1.0 2026-12-31 12:00:00 clib4devs Exp $
 */
#include <sys/socket.h>
#include <unistd.h>

#include "fortify.h"

ssize_t
__read_chk(int fd, void *buffer, size_t n, size_t room) {
    if (n > room)
        __chk_fail();
    return read(fd, buffer, n);
}

ssize_t
__recv_chk(int fd, void *buffer, size_t n, size_t room, int flags) {
    if (n > room)
        __chk_fail();
    return recv(fd, buffer, n, flags);
}

ssize_t
__recvfrom_chk(int fd, void *buffer, size_t n, size_t room, int flags, struct sockaddr *address, socklen_t *length) {
    if (n > room)
        __chk_fail();
    return recvfrom(fd, buffer, n, flags, address, length);
}

char *
__getcwd_chk(char *buffer, size_t n, size_t room) {
    if (n > room)
        __chk_fail();
    return getcwd(buffer, n);
}
