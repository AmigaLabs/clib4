# Clib4 - C runtime library for AmigaOS4

[![License](https://img.shields.io/badge/License-BSD%203--Clause-blue.svg)](https://opensource.org/licenses/BSD-3-Clause)

## What is this?

This is a fork of <a href="https://github.com/adtools/clib2">official clib2</a> present in adtools.
The point of this library is to make it Amiga OS4 only to maintain it easily and add all missing clib2 features that are
hard to add also on classic amigas.
Classic amigas has also ixemul that is the most complete, <a href="POSIX.md">POSIX</a> compliant, library we have. It is
useless share code that most probably no one will use.
Te goal is to try to make it <a href="POSIX.md">POSIX</a> compliant and fix also all C++ problems we have with newer
compilers.
All warnings (except really few one) produced by GCC 10 and above are now gone.  
All **deprecated** OS4 functions are replaced by modern OS4 one

For the original README follow this <a href="https://github.com/adtools/clib2">link</a>

## Limitations and caveats

The new functions and code, most of the time are tested and some tests has been added to be sure that added features and
functions are working correctly.
Usually all new functions has been tested against linux.  
If you find any issue please <a href="https://github.com/afxgroup/clib2/issues">report it</a>.

### wordexp() and command substitution

`wordexp()` is fully supported, but *command substitution* (the `` `...` `` and `$(...)` constructs) requires a POSIX `sh` shell to be installed on the system (for example in `C:`), because clib4 runs the command through `sh -c` using `spawnvpe()` instead of `fork()`+`execve()`. The stock AmigaOS 4 shell is **not** a POSIX shell and cannot be used for this purpose.
All other expansions (word splitting, quoting, tilde, parameter and arithmetic expansion, globbing) work without `sh`. If `sh` is not installed, command substitution will fail and `wordexp()` will return an error.
Note that the AmigaOS 4 `sh` port is not 100% POSIX compliant, so very complex shell constructs may behave differently than on Linux.

## Shared library

`clib4` now is an AmigaOS4 shared library. This means that you have to install `clib4.library` in LIBS: folder.  
Thanks to shared library now the exe files will be smaller since libc.a/so are just stubs to main library files.

### Libraries

Clib4 now has also a working shared version called `libc.so`. And of course also all other libs. Don't use newlib .so
files when linking because **it will not work**

If you want to use `dlopen`/`dlsym` with shared objects:

**YOU MUST** compile your Clib4 version of library you want to use!  
**DON'T TRY TO USE** newlib shared objects because it will crash badly!  
**DON'T USE** static libraries otherwise you could have undefined symbols!

The plain `libc.a` now contains also `libnet.a`, `libunix.a`. Socket support and floating point support are always
enabled.  
Soft float version is not available (at moment).

Clib4 is always thread safe

If you want to use the shared version of library remember to pack your OS4 software with all clib4 shared objects
otherwise the elf loader will try to load objects from SOBJS: and it will load newlib one.  
**DON'T overwrite SOBJS: files with your Clib4 files** otherwise OS4 most probably will not load them, and you could
have problems running existent software!

### New memory allocator

Clib4 now use `wmem` allocator from WireShark that is faster than previous one, and it seems more robust and with a cleaner
and portable code.  
You can choose at runtime (for test purpose) which kind of allocators want to use setting `CLIB4_MEMORY_ALLOCATOR` env variable.  
At moment you can use:

| Value | Allocator                 |  
|-------|---------------------------|
| 1     | WMEM_ALLOCATOR_SIMPLE     |
| 2     | WMEM_ALLOCATOR_BLOCK      |
| 3     | WMEM_ALLOCATOR_STRICT     |
| 4     | WMEM_ALLOCATOR_BLOCK_FAST |
| 5     | WMEM_ALLOCATOR_GUARD      |
| 6     | WMEM_ALLOCATOR_GUARD_BEFORE |

The default one is `WMEM_ALLOCATOR_BLOCK`. `WMEM_ALLOCATOR_SIMPLE` can crash on some situation. Please refer to `wmem/wmem_core.h` for all details. 

#### Finding memory errors

`CLIB4_MEMORY_ALLOCATOR=5` gives each allocation pages of its own, which end at a page that the MMU keeps closed. A
program that reads or writes behind an allocation, or uses memory it has freed, stops at that very instruction; before the
system's crash report, clib4 says on the error output and the serial port which memory it was and who allocated and freed
it. Memory freed twice, a pointer that `malloc()` did not return, and writes that are too close to the allocation for
the MMU to see (found when it is freed) are reported in the same way, and the program ends with `abort()`. No new build is
needed, but only programs that are not stripped show the names of their functions.

`6` has the closed page before the allocation instead.

- Each allocation takes at least 8 KB, and freed memory stays closed until there are 32 MB of it (`CLIB4_MEMORY_KEEP`, in MB).
- The closed page begins at a multiple of 16 bytes: reading up to 15 bytes behind an allocation is not noticed.
- Only what goes through `malloc()` is guarded, not variables. On ARM there is no report before the crash.

`CLIB4_LEAK_CHECK=1` works with all allocators. At the end it reports memory that was not freed and to which no pointer is
left in the data of the program, by the place that allocated it; files and sockets that are still
open; and signals that were not freed. Memory that only a local variable of `main()` points to when the program calls `exit()`
counts as lost, and so does what only the data of a shared object points to. With it `malloc_dump()` also shows who made the allocations.

Set these variables for the one program only, with `Set` in its Shell, as all programs see them in `ENV:`.

To enable memory debug set `MEMORY_DEBUG` to 1 in `wmem_core.h` or pass it in GNUMakefile when compiling

### Optimized AMCC functions

Some functions like (memchr, memcmp, memcpy and some other) are optimized for SAM440 and SAM460.
Feel free to add other CPU versions.

### Altivec

`libmotovec` has been added to clib4 and enable some altivec functions. Altivec optimizations are not enabled at program
start except if you recompile clib4 with *ENABLE_ALTIVEC_AT_START*.  
However two new methods (**enableAltivec** and **disableAltivec**) are present and you can use them to enable or disable
optimizations at runtime.  
Keep in mind that clib4 is not compiled with altivec optimizations for all files.

### SPE

`libcfsl_e500` (thanks to wayback machine..) has been added to clib4 providing some optimized functions. To compile
*e500* functions pass SPE=true at makefile.  
However to compile these functions you need a compiler that supports SPE ABI. The latest gcc version that supports SPE
is gcc8.

SPE code passes floating point values in general purpose registers, where code for the classic FPU passes them in
floating point registers. The SPE build of clib4.library therefore has two interfaces: SPE programs use the `spe`
interface, and classic programs keep using `main`, where the functions that take or return floating point values have
entry points that convert them. So an A1222 with the SPE clib4.library installed runs both classic and SPE clib4
programs. See `library/shared_library/classic_abi.h`.

### Shared objects

Shared objects **are working** also with clib4 (there is an example under test_programs/dlopen folder).
However, shared objects needs the beta elf.library not yet released to public

### Large file support

Large files are now supported and tested (A working version of p7zip has been tested with a 8GB file without any
problem).

### SYSV functions

Clib4 now contains **shm***, **msg*** and **sem*** functions.
<a href="http://www.os4depot.net/share/development/library/misc/sysvipc.lha">SYSV IPC</a> library is now fully
integrated into clib4 library and doesn't need any external resource

### Unix path support

`libunix` doesn't exists anymore but you can enable/disable unix support at any time. By default, unix support is
disabled. If you want to enable it at runtime you can create a `.unix` file inside the exe directory or use **enableUnixPaths()** function in your software.  
You can also disable it at runtime using **disableUnixPaths()**. However, is not recommended to enable and disable it at
runtime because you could have problems with internal structures.

### wchar / wctype

All **wctype** functions should be working correctly now. We need a valid test suite.  
All **wchar** functions aree now implemented and tested but maybe something is not working correctly.
There are no valid tests except a little few so if you find any issue
please <a href="https://github.com/afxgroup/clib2/issues">report it</a>.

### Locale

Locales relies always to OS4 locales but now you can set the encoding so wide functions will work correctly.
Accepted encodings are:

`C-UTF-8`
`C-EUCJP`
`C-SJIS`
`C-JIS`
`ISO-8859-1`

### Math library

Math library has been replaced with openlibm (https://github.com/JuliaMath/openlibm).   
This version is faster and more compatible and contains also fenv support that wasn't implemented in clib4.

### Complex numbers

Complex numbers has been added to libm and tests has been added to test that everything is working correctly.  
A lot of other functions has been added trying to make OS4 ports easier.

### libauto

Clib4 now contain also libauto with almost all OS4 components. We'll try to keep them updated.

### libpthread

Clib4 now contain a native pthread implementation with some functions are not present in the pthread.library.  
All mutex* function now use OS4 Mutexes instead of Semaphores

To look for deadlocks in a program with threads, set the env variable `CLIB4_LOCK_CHECK` to 1 before you start it:
libpthread then reports locks that are taken in different orders, also if the deadlock did not happen, and other wrong
uses of them. With 2 the program stops with `abort()` at the first report. See `library/pthread/README.md`.

### librt

aio* functions are present, and they are in librt (like on linux). Pthreads are needed to use all aio* functions

### libresolv

Added resolv library to use dns functions. A lot of socket functions that was using bsdsocket.library now use this
library.
And thanks to this library more functions have been added to socket library

### libcrypt

Added crypt library that implements crypt and crypt_r

* ##### About salt

The characters that can be specified are [a-zA-Z0-9. /]. Lowercase alphabets, uppercase alphabets, numbers,'.' And'/'.

By adjusting the format of the salt passed to the crypt function, you can ** specify the hash algorithm **. Make salt
like $ (id) $ (salt string) $. id is a number to specify the hash algorithm. (The hash algorithm will be described
later) (By the way, the $ mark at the end of the salt string can be omitted.)

* ##### Salt id and hash algorithm

Correspondence table between id and hash algorithm

| ID | Hash algorithm |  
|----|----------------|
| 1  | MD5            |
| 2a | Blowfish       |
| 5  | SHA-256        |
| 6  | SHA-512        |

If not specified, it will be DES. DES is very vulnerable and is not recommended because it uses only 2 characters for
Salt and only recognizes passwords for up to 8 characters.

| Hash algorithm | Number of characters in the hashed string |  
|----------------|-------------------------------------------|
| MD5            | 22 Characters                             |
| SHA-256        | 43 Characters                             |
| SHA-512        | 86 Characters                             |

Number of characters in salt DES: Fixed to 2 characters (only the first 2 characters of the salt string are seen, the
characters after that are ignored) MD5: Up to 8 characters (see only the first 8 characters of the salt string, the
characters after that are ignored)

About the security of the hash algorithm DES<MD5<SHA-256<SHA-512 And, the larger the id number, the higher the safety.

Use `-lcrypt` option when linking.

### UNIX sockets (AF_UNIX)

clib4 now supports emulated UNIX sockets. Since roadshow and OS4 doesn't support them natively, UNIX sockets are
emulated via
native sockets. The user doesn't need to change anything in the linux code. Everything will be transparent.

### Debug

To use `debug` functions you have to explicitly pass `DEBUG=true` to GNUMakefile.os4 and
debug functions will be enabled
If you want debug information in a non-debug build of the library you can pass `STABS=-g` to GNUMakefile.

### Finding errors in programs

**libubsan**: a program compiled and linked with `-fsanitize=undefined` (GCC 6 to 15, C and C++) says on the standard error
output where it does what C does not define, and goes on:

```
main.c:12:9: runtime error: signed integer overflow: 2147483647 + 1 cannot be represented in type 'int'
```

Each place is reported once. Without the library, `-fsanitize=undefined -fsanitize-undefined-trap-on-error` (also
`-fsanitize-trap=undefined` in newer versions) stops the program without a word. `UBSAN_OPTIONS` has settings, separated by `:`

| Option             | Default | Meaning                                                       |
|--------------------|---------|---------------------------------------------------------------|
| `halt_on_error`    | 0       | 1: the first report ends the program                          |
| `exitcode`         | 1       | what the program returns then                                 |
| `print_stacktrace` | 0       | 1: the calls that led to the place follow (see `execinfo.h`)  |

With `-fno-sanitize-recover=undefined` every report ends the program. Limits: other options of GCC's library are ignored;
`-static` and `-static-libubsan` do not link, as GCC then wants a file `libsanitizer.spec` (the library is linked statically
anyway); the other sanitizers (`address`, `thread`, `leak`) do not exist here; names of C++ templates in the reports of
`-fsanitize=vptr` are in the form of the linker (`c++filt -t` translates them); GCC 6 sometimes names the type of an array
where it means that of its elements. Code compiled by clang is not supported.

**_FORTIFY_SOURCE**: with `-O1` or more and `-D_FORTIFY_SOURCE=1` or `2`, calls that write to a buffer whose size the
compiler knows check it: the copying, filling and appending functions of `string.h` (but not `strlcpy()` and `strlcat()`),
`sprintf()`, `snprintf()`, `vsprintf()`, `vsnprintf()`, `fgets()`, `fread()`, `read()`, `recv()`, `recvfrom()` and
`getcwd()`. One that would write too much prints `*** buffer overflow detected ***: terminated` and calls `abort()`. With 2,
the functions for strings may not write over the end of a member of a structure either; higher values are as 2. `%n` is
allowed in every format. Functions for wide characters are not checked, and there are no checks with clang.

**-finstrument-functions**: programs compiled with it can be linked. `__cyg_profile_func_enter()` and
`__cyg_profile_func_exit()` do nothing until the program defines its own.

All of this is linked into the program, so it runs with any clib4.library that the program could use before. It is not
tested on ARM. The tests are in `test_programs/ubsan`, `test_programs/fortify` and `test_programs/profile/instrument*.c`.

### Profiler

`CLIB4_PROFILE=<file>` shows where a program spends its CPU time, without building it anew. 250 times a second
(`CLIB4_PROFILE_RATE`, at most 2000) a process of clib4 looks at the stack of each thread that has used CPU time since the last
look. At the end of the program the file has a line for each stack, with its time in microseconds:

    main;main;parse;next_word 181330
    threads;worker;compress 92114

`flamegraph.pl` and speedscope.app read it. A program must not be stripped, or it shows offsets instead of names. Time
in which a program waits is not in it. PowerPC only. All programs that see the variable write to the same file: use `Set` in
the Shell of the one program, not `SetEnv`.

### Misc

Clib4 now supports opening directories with open() and opendir() functions. There are also new other functions that are
used with fd int files.
Check `fcntl.h` for details

### Known problems

Don't call `exit()` function in an `alarm()` handler otherwise your program will be stuck at exit.  
All *crt* files needs to be compiled with -fno-aggressive-loop-optimizations! Otherwise you will have problems during
constructors/destructors executions

### TODO

- ~~There are some memory leaks at clib4 end needs to be tracked down~~
- Try to use Microsoft <a href="https://github.com/microsoft/mimalloc">`mimalloc`</a> as memory allocator that should be
  faster when there are multiple cores.
- ~~Add a test suite~~
- Try to use some functions/headers from https://github.com/attractivechaos/klib to improve speed
- Use a good locale implementation

### Test Suite

A comprehensive test suite for clib4 is available in the `tests/` directory with 318 tests covering:
- String functions (78 tests)
- Standard library functions (55 tests)
- Standard I/O functions (54 tests)
- Math functions (91 tests)
- Time functions (40 tests)

To build and run the tests:
```bash
cd tests
make run
```

For more information, see [tests/README.md](tests/README.md).

### Libraries repository

A repository with pre packaged libraries is present and ready to use for debian like systems.
You can find all informations to the following <a href="https://github.com/AmigaLabs/clib4/wiki/Clib4-apt-packages-repository">wiki page</a>.

A list of packages can be found into public <a href="https://clib4pkg.amigasoft.net/ubuntu/dists/focal/main/binary-amd64/Packages">Packages</a> file.

## ARM (ARiAOS4)

clib4 also builds for ARM, the other targets of ARiAOS4. The PowerPC build for AmigaOS 4 is
not changed by any of this.

| Target | Make option | Machine | Build tree |
|--------|-------------|---------|------------|
| ARMv7, little endian, soft float | `TARGETARCH=arm` | Raspberry Pi 2, 3 and 4 | `build/arm` |
| AArch64, 32-bit pointers (`-mabi=ilp32`) | `TARGETARCH=arm64` | Raspberry Pi 5 | `build/arm64` |

The design is the PowerPC one:
- `clib4.library` is the C library, in `LIBS:`.
- `libc.a` and `libm.a` hold only the stubs that jump through the library's interface.
- `libpthread.a` and `crtbegin.o`/`crtend.o` are linked into each program.

The interface offsets are the PowerPC ones, so both architectures share one vector table.
On ARM the library is a relocatable object (`ld -r`), the form `elf.library` loads.

### Building

You need the `arm-amigaos` (or `aarch64-amigaos`) cross toolchain, and the ARiAOS4 tree
the library is built in: its `src/sdk` (`SDKROOT`) and its kernel headers
(`EXECEXT_INCLUDE`). The defaults are the paths of clib4 as the `src/libs/clib4` submodule
of ARiAOS4.

```bash
make -f GNUmakefile.os4 TARGETARCH=arm arm-clib4 arm-libc -j8
make -f GNUmakefile.os4 TARGETARCH=arm64 arm-clib4 arm-libc -j8
```

The result is:
- `build/arm/clib4.library`, with its symbols in `clib4.library.debug`;
- `build/arm/lib/` with `libc.a`, `libm.a`, `libpthread.a`, `crtbegin.o` and `crtend.o`.

Do not use the `all` target for ARM: it runs `gitver`, which rewrites `library/c.lib_rev.h`.

Programs are linked as ET_REL commands. The `arm-clib4-gcc` wrapper of ariaos4-libs does
it for you (set `ARIAOS4_TREE` to the tree). By hand, the order is:
1. `crtbegin.o`;
2. the program;
3. `libpthread.a`, if the program uses threads;
4. `libc.a`, `libm.a` and libgcc, in one group;
5. `crtend.o`, last.

[README-ARM.md](README-ARM.md) has the details.

### ARIAOS4 and the source guards

- **ARM code** is behind `#if defined(__arm__) || defined(__aarch64__)` in the sources, and
  behind `TARGETARCH` in the makefiles.
- **ARiAOS4 code** is behind `#ifdef ARIAOS4`. This is what needs the ARiAOS4 kernel's own
  interface (`execext`): the ledger in `shared_library/reap.c`, which closes the files,
  locks, threads and memory of a program killed from outside.
- **Who defines `ARIAOS4`:** ARM builds always do. A PowerPC build for ARiAOS4 does it with
  `ARIAOS4=1`, and needs `EXECEXT_INCLUDE` only then. A stock AmigaOS 4 build defines
  neither.
- **The ABI is the same in every build.** `struct _clib4` keeps `__reap_tracked` at its
  end, and the interface keeps `__reap_start_thread` at offset 4548, which is a plain
  `CreateNewProcTagList()` outside ARiAOS4. So a program built for one runs with the
  library of the other.

Under ARIAOS4 two more things change:
- The wmem block allocator takes 256 KB blocks from the system instead of 8 MB, and keeps a
  table of them for the reaper.
- A write-enabled `open()` of an existing file uses `MODE_READWRITE`, because ARiAOS4's FAT
  handler shares `MODE_OLDFILE` read-only.

### Differences from PowerPC

- **Byte order.** ARM is little endian: `BYTE_ORDER` comes from `__BYTE_ORDER__`, and
  `htonl()` and friends swap.
- **Floating point.** ARMv7 is soft float, and there `long double` is `double`: the 128-bit
  `long double` functions forward to the `double` ones. The PowerPC double-double support
  is not built.
- **`ucontext`.** `getcontext()` and friends return `ENOSYS`.
- **Not built on ARM:** `libprofile` and the AltiVec, SPE and 4xx `cpu/` variants.
- **CPU time.** The ARM exec does not call `tc_Launch`/`tc_Switch`, so `clock()`,
  `times()`, `getrusage()` and the CPU-time clocks give the time since the program started.

## Legal status

Because this library is in part based upon free software it would be uncourteous not to make it free software itself.
The BSD license would probably be appropriate here.

BSD 3-Clause License

Copyright (c) 2016, Olaf Barthel
Copyright (c) 2021, Clib4Developers
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

* Redistributions of source code must retain the above copyright notice, this
  list of conditions and the following disclaimer.

* Redistributions in binary form must reproduce the above copyright notice,
  this list of conditions and the following disclaimer in the documentation
  and/or other materials provided with the distribution.

* Neither the name of the copyright holder nor the names of its
  contributors may be used to endorse or promote products derived from
  this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

### SYSV

Thanks to Peter Bengtsson for SYSV implementation

### Math library

> The PowerPC math library is based in part on work by Sun Microsystems:
>
>Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
>
>Developed at SunPro, a Sun Microsystems, Inc. business.
> Permission to use, copy, modify, and distribute this
> software is freely granted, provided that this notice
> is preserved.

> Most of (actual) wchar functions are based in part from newlib code.
> Copyright (c) 1990 The Regents of the University of California.
> All rights reserved.
>
>Redistribution and use in source and binary forms are permitted
> provided that the above copyright notice and this paragraph are
> duplicated in all such forms and that any documentation,
> and other materials related to such distribution and use
> acknowledge that the software was developed
> by the University of California, Berkeley. The name of the
> University may not be used to endorse or promote products derived
> from this software without specific prior written permission.
> THIS SOFTWARE IS PROVIDED ``AS IS'' AND WITHOUT ANY EXPRESS OR
> IMPLIED WARRANTIES, INCLUDING, WITHOUT LIMITATION, THE IMPLIED
> WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE.

> iconv code license
> Copyright (c) 2003-2004, Artem B. Bityuckiy
>
>Redistribution and use in source and binary forms, with or without
> modification, are permitted provided that the following conditions
> are met:
>1. Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.
>2. Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in the
    documentation and/or other materials provided with the distribution.
>
>THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
> ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
> IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
> ARE DISCLAIMED. IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
> FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
> DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
> OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
> HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
> LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
> OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
> SUCH DAMAGE.
