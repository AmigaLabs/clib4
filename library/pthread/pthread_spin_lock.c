/*
  $Id: pthread_spin_lock.c,v 1.00 2022-07-18 12:09:49 clib4devs Exp $

  Copyright (C) 2014 Szilard Biro
  Copyright (C) 2018 Harry Sintonen
  Copyright (C) 2019 Stefan "Bebbo" Franke - AmigaOS 3 port

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#include "common.h"
#include "pthread.h"

int
pthread_spin_lock(pthread_spinlock_t *lock) {
    if (lock == NULL)
        return EINVAL;

    unsigned int cnt = 0;
    while (__sync_lock_test_and_set((int *) lock, 1)) {
        asm volatile("":: : "memory");
        if ((cnt++ & 255) == 0) {
            if (__pthread_exit_runs) {
                /* The one that has the lock may wait for ever. Without the
                 * pause, this thread would also keep the processor from the
                 * main one, which has the exit to do. */
                ThreadInfo *inf = GetCurrentThreadInfo();

                __pthread_wait_begin(inf);
                Delay(1);
                if (__pthread_wait_end(inf))
                    __pthread_end_now(inf);
            } else
                sched_yield();
        }
    }

    return 0;
}