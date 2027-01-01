/*
  $Id: pthread_rwlock_unlock.c,v 1.00 2022-07-18 12:09:49 clib4devs Exp $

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
pthread_rwlock_unlock(pthread_rwlock_t *lock) {
    if (lock == NULL)
        return EINVAL;

    // An uninitialized rwlock should not be silently initialized during unlock
    if (SemaphoreIsInvalid(lock->semaphore))
        return EINVAL;

    //if (!SemaphoreIsMine(&lock->semaphore))
    // if no one has obtained the semaphore don't unlock the rwlock
    // this can be a leap of faith because we don't maintain a separate list of readers
    // held exclusively the count is positive, held shared it is positive
    // or negative depending on the system's exec: only 0 means free
    if (((struct SignalSemaphore *)lock->semaphore)->ss_NestCount == 0) {
        LOCK_CHECK(__lock_check_released(lock, LO_RWLOCK, __builtin_return_address(0)));
        return EPERM;
    }

    LOCK_CHECK(__lock_check_released(lock, LO_RWLOCK | LO_FREES | (SemaphoreIsMine(lock->semaphore) ? LO_MINE : 0),
                                     __builtin_return_address(0)));
    ReleaseSemaphore(lock->semaphore);

    return 0;
}