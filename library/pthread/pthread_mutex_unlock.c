/*
  $Id: pthread_mutex_unlock.c,v 1.00 2022-07-18 12:09:49 clib4devs Exp $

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
pthread_mutex_unlock(pthread_mutex_t *mutex) {
    if (mutex == NULL)
        return EINVAL;

    if (mutex->mutex == NULL) {
        int ret = _pthread_mutex_lazy_init(mutex);
        if (ret != 0)
            return EINVAL;
    }

    LOCK_CHECK(__lock_check_released(mutex, MutexIsMine(mutex) ? LO_MINE : MUTEX_KIND(mutex) == PTHREAD_MUTEX_NORMAL ? LO_FREES : 0,
                                      __builtin_return_address(0)));

	if (MUTEX_KIND(mutex) != PTHREAD_MUTEX_NORMAL && !MutexIsMine(mutex))
		return EPERM;

	/* A recursive mutex locked again by its owner stays the owner's until the last unlock. */
	if (MUTEX_KIND(mutex) == PTHREAD_MUTEX_RECURSIVE && mutex->kind >= MUTEX_NEST_ONE)
		mutex->kind -= MUTEX_NEST_ONE;
	else
		mutex->owner = NULL;
	MutexRelease(mutex->mutex);

    return 0;
}