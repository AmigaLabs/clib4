/*
 * $Id: poll.c,v 1.1 2024-07-04 11:50:0 clib4devs Exp $
*/

#ifndef  _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#ifndef _SOCKET_HEADERS_H
#include "socket_headers.h"
#endif /* _SOCKET_HEADERS_H */

/* One more than the highest open descriptor in the array; 0 if none is open. */
static int
count_poll_descriptors(const struct pollfd *pArray, nfds_t n_fds) {
    struct _clib4 *__clib4 = __CLIB4;
    int num_fds = 0;
    nfds_t i;

    for (i = 0; i < n_fds; i++) {
        if (pArray[i].fd >= num_fds && __get_file_descriptor(__clib4, pArray[i].fd) != NULL)
            num_fds = pArray[i].fd + 1;
    }

    return num_fds;
}

/* The sets must hold num_fds descriptors. */
static void
map_poll_spec(struct pollfd *pArray, nfds_t n_fds, int num_fds, fd_set *pReadSet, fd_set *pWriteSet, fd_set *pExceptSet) {
    register nfds_t i;             /* loop control */
    register struct pollfd *pCur;  /* current array element */
    struct _clib4 *__clib4 = __CLIB4;

    ENTER();

    SHOWPOINTER(pArray);
    SHOWVALUE(n_fds);
    SHOWPOINTER(pReadSet);
    SHOWPOINTER(pWriteSet);
    SHOWPOINTER(pExceptSet);

    /*
       Map the poll() structures into the file descriptor sets required
       by select().
    */
    for (i = 0, pCur = pArray; i < n_fds; i++, pCur++) {
        /* POSIX: an entry whose fd is negative is ignored and its revents
           set to 0. */
        pCur->revents = 0;

        if (pCur->fd < 0)
            continue;

        /* One at or above num_fds was not open when the sets were made. */
        /* The descriptor itself, not the one it is a dup() of: its own flags
           are those that select() looks at. */
        struct fd *fd = (pCur->fd < num_fds) ? __get_file_descriptor_dont_resolve(__clib4, pCur->fd) : NULL;
        if (fd == NULL) {
            pCur->revents = POLLNVAL;
            continue;
        }

        if (pCur->events & POLLIN) {
            /* "Input Ready" notification desired. */
            FD_SET(pCur->fd, pReadSet);
        }

        if (pCur->events & POLLOUT) {
            /* "Output Possible" notification desired. */
            FD_SET(pCur->fd, pWriteSet);
        }

        if (pCur->events & POLLPRI) {
            /* "Exception Occurred" notification desired. (Exceptions include out of band data.) */
            FD_SET(pCur->fd, pExceptSet);
        }

        /* Always set FDF_POLL so that select_signal knows this descriptor
           is under poll control and does not call ExamineObjectTags on
           something that is not a real file. */
        SET_FLAG(fd->fd_Flags, FDF_POLL);

        /* select() leaves out standard streams that are not interactive. */
        if (pCur->fd == STDOUT_FILENO || pCur->fd == STDERR_FILENO)
            SET_FLAG(fd->fd_Flags, FDF_WRITE | FDF_IS_INTERACTIVE);
    }

    LEAVE();
}

static struct timeval *
map_timeout(int poll_timeout, struct timeval *pSelTimeout) {
    struct timeval *pResult;

    /*
       Map the poll() timeout value into a select() timeout.  The possible
       values of the poll() timeout value, and their meanings, are:

       VALUE	MEANING

       -1	wait indefinitely (until signal occurs)
        0	return immediately, don't block
       >0	wait specified number of milliseconds

       select() uses a "struct timeval", which specifies the timeout in
       seconds and microseconds, so the milliseconds value has to be mapped
       accordingly.
    */

    assert(pSelTimeout != (struct timeval *) NULL);

    /* POSIX: any negative timeout waits indefinitely, not only -1. */
    if (poll_timeout < 0)
        poll_timeout = -1;

    switch (poll_timeout) {
        case -1:
            /*
               A NULL timeout structure tells select() to wait indefinitely.
            */
            pResult = (struct timeval *) NULL;
            break;
        case 0:
            /*
               "Return immediately" (test) is specified by all zeros in
               a timeval structure.
            */
            pSelTimeout->tv_sec = 0;
            pSelTimeout->tv_usec = 0;
            pResult = pSelTimeout;
            break;
        default:
            /* Wait the specified number of milliseconds. */
            pSelTimeout->tv_sec = poll_timeout / 1000;  /* get seconds */
            poll_timeout %= 1000;                       /* remove seconds */
            pSelTimeout->tv_usec = poll_timeout * 1000; /* get microseconds */
            pResult = pSelTimeout;
            break;
    }

    return pResult;
}

static void
map_select_results(struct pollfd *pArray, unsigned long n_fds, fd_set *pReadSet, fd_set *pWriteSet, fd_set *pExceptSet) {
    register unsigned long i;      /* loop control */
    register struct pollfd *pCur;  /* current array element */

    for (i = 0, pCur = pArray; i < n_fds; i++, pCur++) {
        /* Skip negative fds, and fds already marked POLLNVAL (not open),
           which are in none of the sets. */
        if (pCur->fd < 0 || (pCur->revents & POLLNVAL))
            continue;

        /* The sets are shared by every entry for the same fd: report only
           the events this entry asked for. */
        if ((pCur->events & POLLPRI) && FD_ISSET(pCur->fd, pExceptSet)) {
            pCur->revents |= POLLPRI;
        }

        if ((pCur->events & POLLIN) && FD_ISSET(pCur->fd, pReadSet)) {
            pCur->revents |= POLLIN;
        }

        if ((pCur->events & POLLOUT) && FD_ISSET(pCur->fd, pWriteSet)) {
            pCur->revents |= POLLOUT;
        }
    }

    return;
}

/*
 * poll_cleanup — Clear the temporary FDF_POLL flag after select returns.
 */
static void
poll_cleanup(struct pollfd *pArray, nfds_t n_fds) {
    struct _clib4 *__clib4 = __CLIB4;
    nfds_t i;
    struct pollfd *pCur;

    for (i = 0, pCur = pArray; i < n_fds; i++, pCur++) {
        if (pCur->fd < 0)
            continue;

        struct fd *fd = __get_file_descriptor_dont_resolve(__clib4, pCur->fd);
        if (fd == NULL)
            continue;

        CLEAR_FLAG(fd->fd_Flags, FDF_POLL);
    }
}

int
__poll(struct pollfd *fds, nfds_t nfds, int timeout, uint32_t *signals) {
    struct _clib4 *__clib4 = __CLIB4;
    fd_set small_sets[3];                       /* enough below FD_SETSIZE */
    unsigned long *sets = small_sets[0].fds_bits; /* the three sets, one after the other */
    size_t set_longs = sizeof(fd_set) / sizeof(unsigned long); /* size of each */
    fd_set *read_descs;                         /* input file descs */
    fd_set *write_descs;                        /* output file descs */
    fd_set *except_descs;                       /* exception descs */
    struct timeval stime;                       /* select() timeout value */
    int ready_descriptors;                      /* function result */
    int num_fds;                                /* highest fd value plus one */
    struct timeval *pTimeout;                   /* actually passed */

    if ((fds == NULL) && (nfds != 0)) {
        __set_errno(EFAULT);
        return -1;
    }

    /* poll() has no FD_SETSIZE limit: make larger sets when a descriptor
       needs them. */
    num_fds = count_poll_descriptors(fds, nfds);
    if (num_fds > FD_SETSIZE) {
        set_longs = ((size_t) num_fds + 31) / 32;
        sets = __calloc_r(__clib4, 3 * set_longs, sizeof(*sets));
        if (sets == NULL) {
            __set_errno(EAGAIN);
            return -1;
        }
    } else {
        memset(small_sets, 0, sizeof(small_sets));
    }

    read_descs = (fd_set *) sets;
    write_descs = (fd_set *) (sets + set_longs);
    except_descs = (fd_set *) (sets + 2 * set_longs);

    memset(&stime, 0, sizeof(stime));

    /* Map the poll() file descriptor list in the select() data structures. */
    map_poll_spec(fds, nfds, num_fds, read_descs, write_descs, except_descs);

    /* Map the poll() timeout value in the select() timeout structure. */
    pTimeout = map_timeout(timeout, &stime);

    /* An entry that is not open is already a result (POLLNVAL): only look
       at the others, do not wait. */
    for (nfds_t k = 0; k < nfds; k++) {
        if (fds[k].revents & POLLNVAL) {
            stime.tv_sec = 0;
            stime.tv_usec = 0;
            pTimeout = &stime;
            break;
        }
    }

    /* Make the select() call. */
    if (signals)
        ready_descriptors = waitselect(num_fds, read_descs, write_descs, except_descs, pTimeout, (long unsigned int *) signals);
    else
        ready_descriptors = select(num_fds, read_descs, write_descs, except_descs, pTimeout);

    if (ready_descriptors >= 0) {
        nfds_t i;

        map_select_results(fds, nfds, read_descs, write_descs, except_descs);

        /* POSIX: poll() returns the number of entries whose revents is not
           0, POLLNVAL entries included. select() counts descriptors, a
           socket that is ready both ways twice, and knows nothing of
           entries: the same descriptor in two of them is counted once. */
        ready_descriptors = 0;
        for (i = 0; i < nfds; i++) {
            if (fds[i].revents != 0)
                ready_descriptors++;
        }
    }

    /* Clear temporary flags. */
    poll_cleanup(fds, nfds);

    if (sets != small_sets[0].fds_bits)
        __free_r(__clib4, sets);

    return ready_descriptors;
}

int
poll(struct pollfd *fds, nfds_t nfds, int timeout) {
    return __poll(fds, nfds, timeout, 0);
}