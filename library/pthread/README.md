# POSIX Threads for Clib4 based on AROS/MOS version (thanks to joakim ports)

This library implements a subset of the POSIX Threads standard on top of the native Amiga APIs (SignalSemaphores, signals, processes, etc.). 

## Limitations

Due to underlying API limitations detached threads are not supported. 

## Lock order checker

`setenv CLIB4_LOCK_CHECK 1` switches it on for the programs started after that, `2` also calls `abort()` at the first
report, and without the variable (or with 0) it is off: each lock and unlock then only tests a variable. The program has
to be linked with this version of libpthread; no other change is needed. With C++ and GCC the same holds for
`std::mutex` and the other locks, with `-athread=pthread`.

Reports go to stderr and to the debug output, each one once:

* **possible deadlock**: a thread took lock B while it held A, and another time B was held and A taken. Two threads that
  do this at the same moment wait for each other for ever. It is reported even if that never happened. The same for a
  circle of up to 16 locks.
* a normal mutex locked again by its owner, or a write lock asked for by a thread that has the read lock: said before
  the thread hangs.
* an unlock by a thread that does not hold the lock, or of one that nobody holds.
* a locked mutex or read-write lock that is destroyed.
* a thread that ended and still holds a lock. Not for threads that `exit()` ends.

An example. The addresses are return addresses, names need a program that is not stripped:

```
[clib4] lock check: possible deadlock, 2 locks are taken in different orders
  thread 2 'second' took mutex 0x59a6a0b0 while it held mutex 0x59a6a0c0:
      #0 0x7f8a7898 b_then_a+0x4c [RAM:prog]
      #1 0x7f8a7cf0 ThreadBody+0x284 [RAM:prog]
    it had taken mutex 0x59a6a0c0 here:
      #0 0x7f8a788c b_then_a+0x40 [RAM:prog]
      #1 0x7f8a7cf0 ThreadBody+0x284 [RAM:prog]
  thread 2 'first' took mutex 0x59a6a0c0 while it held mutex 0x59a6a0b0:
      #0 0x7f8a772c a_then_b+0x3c [RAM:prog]
  ...
```

(Both are thread 2: the first one had ended, and its number was free again.)

What does not count:

* `trylock` and the timed locks do not wait for ever, so taking a lock with them is no order. What is taken while that
  lock is held is one.
* Two orders that were always used under a common third lock. If one of them is later used without it, it is reported.
* Two readers do not wait for each other. (They can, if a writer waits between them; this is not looked for.)
* A condition wait while another lock is held is not reported by itself, only if taking the mutex again at its end is
  against an order.
* A mutex that was destroyed, or initialised again, starts anew at the same address.

Limits:

* Only orders that happened in this run are known. One order used only before the threads start and the other one only
  after it are reported, although they cannot meet.
* A new order is reported with the shortest circle it closes, not with each one.
* Spin locks, `pthread_once()`, semaphores, and exec's own semaphores and mutexes are not followed.
* 4096 locks with an order, 2048 locks held at once, 8192 orders and 50 reports. If one of these is used up, that is said
  once, and the rest goes on. The tables take 2.3 MB, and a lock with its unlock takes about twelve times
  as long.
* A report looks up the names of functions with `backtrace_symbols()`. Two threads that do this at once crash in
  elf.library, so the checker does it one at a time; a program that calls it too, at the same moment, can still crash.
* Locks used by a task that libpthread did not start are followed, but its end is not noticed.

The checker is `lock_order.c`, which is portable and knows nothing of AmigaOS, and `lock_check.c`, which connects it.
Tests: `lock_check.c`, `lock_check_cxx.cpp`, `lock_order_core.c` and `lock_order_model.c` in `test_programs/threads`.

## License

The library is availabe under the zlib license.

## Websites
[http://bszili.morphos.me](http://bszili.morphos.me)
[https://github.com/jaokim/aros-stuff](https://github.com/jaokim/aros-stuff)

## Acknowledgements

This library is not directly based on any existing one, but it was inspired by the following projects:

* [AROS' thread.library](http://aros.sourceforge.net/documentation/developers/autodocs/thread.php) by Rob Norris
* [Amiga SDL](http://aminet.net/package/dev/misc/SDL-Amiga) by Gabriele Greco
* [Pthreads-w32](https://sourceware.org/pthreads-win32) by Ross Johnson
* [winpthreads](http://locklessinc.com/articles/pthreads_on_windows) by Lockless Inc.

## Changes
MOS/Aros #ifdefs has been removed to avoid readability problems