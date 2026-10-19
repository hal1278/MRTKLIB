# MRTKLIB — Windows Platform Layer

> **Status:** Draft (design) · **Target:** native Windows build with MSYS2 UCRT64
>
> This document defines where operating-system dependent code lives in MRTKLIB,
> how shared code decides whether to call an OS API directly, and what each
> OS-dependent service promises to its callers. It is the design basis for a
> staged Windows port of the `mrtk` executable. The rules are written so that
> the shared code stays free of Win32 API calls and of conditional compilation
> on the operating system; Win32 code is confined to one directory that the
> build selects. Statements that still have to be confirmed on Windows are
> collected in section 11 instead of being stated as facts.

---

## 1. Goals and non-goals

**Goals**

- Build and run `mrtk` natively on Windows with MSYS2 UCRT64 (MinGW-w64 GCC,
  the Universal C Runtime, winpthreads). A GUI frontend on Windows drives
  `mrtk run` through the WebSocket RPC, as RTKNAVI drove the RTKLIB server.
- Keep every POSIX behaviour unchanged. Code that moves into the platform layer
  is moved, not rewritten, and is covered by characterization tests first.
- Keep the shared code free of `#ifdef _WIN32` and similar branches. The
  project removed scattered Win32 branches before; this design does not bring
  them back.
- Port in stages, so that each stage builds, runs and is tested on its own
  (section 9).

**Non-goals (for now)**

- MSVC. The design must not preclude it, but nothing is built or tested for it.
  Sections 5.1 and 6 list what an MSVC build would need.
- The interactive console (`mrtk run` with a local or telnet console) on
  Windows. RTKLIB did not build its console server for Windows either; its
  Windows real-time positioning was the RTKNAVI GUI.
- Cygwin or WSL as the product route. Both would make every Windows frontend
  translate paths and serial port names (for example `COM3` to `/dev/ttyS2`).

## 2. Rules

### 2.1 Where OS differences live

The source falls into three groups:

| Group | Where | May call OS-specific APIs |
|---|---|---|
| Shared code | `src/` outside `src/platform/`, `apps/`, `include/` — everything that is built on every platform | No (except as allowed by section 2.2) |
| Platform backends | `src/platform/posix/`, `src/platform/win32/`; the build compiles one of the two | Yes, those of its platform |
| Feature files | Files that implement a feature only some platforms have, such as the interactive console (section 5.11). CMake builds them only where the feature exists | Yes, those of the platforms they are built for |

Shared code, the public headers and the internal platform headers contain no
conditional compilation on the operating system or on macros that system
headers define (for example `_WIN32`, `__linux__`, `CLOCK_MONOTONIC_RAW`,
`B921600`). There are no exceptions to this rule; a difference that is only one
line long still goes into the two backend files. The occurrences that exist
today are tracked as temporary exceptions and disappear as their code moves
(section 7.2). Tests are outside these rules and the checks of section 7;
section 10 describes how POSIX-only tests are handled.

A rule with a size threshold ("small differences may stay in a shared header")
was considered and rejected: the threshold itself becomes a judgement call,
both variants still have to be changed together, and branches in shared files
tend to grow and are hard to remove later.

### 2.2 When shared code may call an OS API directly

Shared code calls an OS API directly only if **the same call, written once, is
correct on every target**. "Correct" means that all of the following are the
same on POSIX and on Windows:

1. the types and meaning of the arguments,
2. the return value and how failure is detected,
3. the calls needed before and after it (initialization, options, clean-up),
4. how the error code is obtained.

If the call is not the same everywhere:

1. If it can be rewritten in a form that is correct everywhere (ISO C, or a
   form both systems provide), the shared code is fixed in place. Example:
   `gmtime(&tv.tv_sec)` becomes a call on a local `time_t`.
2. Otherwise it becomes a platform function. Its contract is written in terms
   of the operation the shared code needs and the result it needs, not as a
   copy of either OS API. Example: starting a non-blocking TCP connection
   returns "connected", "in progress" or "failed".

Every OS API that shared code calls directly gets a row in a table with the
documentation that supports the decision. The table starts with the sockets
(section 5.4) and grows with each service as it is implemented; adding a direct
call means adding a row.

One interim exception is known: until the stage B process launcher exists,
`execcmd()` keeps calling `system()`, whose command language differs between
`sh` and `cmd.exe` (section 5.10).

### 2.3 Behaviour is preserved

Moving code into `src/platform/posix/` must not change what Linux and macOS
users observe. Before code moves, a characterization test pins the current
behaviour (section 10). Behaviour changes, including fixes of existing bugs
found during the port, are separate changes with their own tests.

## 3. Inventory and classification

The inventory covers `src/`, `include/`, `apps/` (all subcommands), the CMake
files and the test registration. The vendored TOML parser is excluded; its only
compiler branch is a warning pragma.

| Class | Meaning | Members | Treatment |
|---|---|---|---|
| 1 | UCRT64 provides the API with POSIX semantics | pthread threads (including stack size), mutexes, condition variables, once, static initializers; C11 atomics; `strcasecmp`, `strncasecmp`, `strtok_r`; `dirent`; `getenv`; `stat`; `gettimeofday` | Called directly (to be listed with evidence, section 2.2) |
| 2a | Same function, but the current call is not portable | `gmtime(&tv.tv_sec)` (2 sites); `uint64_t` printed with `%lx` (5 sites); a redeclaration of `popen` / `pclose` (2 lines); `<sys/select.h>` in the umbrella header (1 line) | Fixed in shared code |
| 2b | Same function, different spelling or arity | `mkdir(path, mode)`; `unsetenv` | Platform function (`compat`) |
| 3 | Different mechanism | sockets; serial ports; standard input; terminal detection; shutdown requests and console control; crash handling; OS entropy; monotonic time and sleep; path splitting and directory creation; process launch; file positions beyond 2 GiB | Platform service (section 5) |
| — | Feature without a Windows implementation | the interactive console | Feature files and a stub (section 5.11) |

Notes on class 1:

- winpthreads implements the pthread API on Windows threads, including static
  mutex and condition variable initializers and `pthread_attr_setstacksize`
  (the stack size is passed to `_beginthreadex`). In a MinGW-w64 cross build
  the pthread users compiled and linked without changes, and none of the
  compile failures of a native MSYS2 build had a pthread cause. winpthreads is
  licensed under MIT and BSD-3-Clause terms. Its DLL, `libwinpthread-1.dll`,
  is already a dependency of builds with RPC (the MSYS2 CivetWeb DLL imports
  it); for a build without RPC it is a new runtime dependency.
- `clock_gettime` and `nanosleep` are also provided by winpthreads, but the
  current tick function only uses a monotonic clock when `CLOCK_MONOTONIC_RAW`
  is defined, which winpthreads does not define. Time therefore belongs to
  class 3 (section 5.2).

Reach by subcommand:

| Subcommand | OS-dependent services it reaches |
|---|---|
| `post`, `ssr2osr`, `bias`, `convert`, `ssr2obs`, `dump`, `l6extract` | files and paths, time, process launch (only to decompress compressed input) |
| `run` | everything above, plus sockets, serial, standard input, terminal detection, shutdown requests, crash handling, entropy, the console |
| `relay`, `cssr2rtcm3` | files and paths, time, sockets, serial, standard input, shutdown requests |

Threads (class 1) are used by `run` and `relay` and by stream downloads; they
need no platform service. All subcommands are linked into one executable, so
even a build that only supports `post` must compile and link the stream code.
Services that a stage has not ported yet are provided as stubs (section 4.2).

## 4. Layer structure

### 4.1 Files

```text
src/platform/
  plat_compat.h       plat_mkdir, plat_unsetenv contracts (implemented)
  plat_time.h         plat_tickget, plat_sleepms contracts (implemented)
  plat_net.h          socket primitive contracts (implemented)
  plat_serial.h       serial device contracts (implemented)
  plat_stdio.h        standard input and binary mode contracts (implemented)
  plat_*.h            remaining service contracts (planned)
  posix/
    compat.c          plat_mkdir, plat_unsetenv (implemented)
    time.c            plat_tickget, plat_sleepms (implemented)
    path.c            path splitting, directory creation
    net.c             socket primitives (implemented on both backends)
    serial.c          serial device (implemented on both backends)
    stdio.c           standard input and binary mode (implemented on both backends)
    signal.c          shutdown requests, crash handler
    random.c          OS entropy
    file.c            64-bit seek and tell (stage B)
    proc.c            process launcher (stage B)
    net_types.h       socket types and system headers (implemented on both backends)
  win32/
    (the same file names)
```

- Both directories contain the same set of files. A missing Windows port is a
  stub file, never a missing file, so the file lists can be compared.
- The implemented `compat.c`, `time.c`, `net.c`, `serial.c` and `stdio.c` sources compile into the
  C11 OBJECT library `mrtk_platform`. Its objects are included in the static `mrtklib`
  archive by linking the OBJECT library with `target_link_libraries`. Platform
  contract tests link only
  `mrtk_platform`, so they can build before the rest of the library is portable.
  `src/platform` and `src/platform/${MRTK_PLATFORM}` are private include
  directories of `mrtk_platform`, `mrtklib`
  and `mrtk` (including the RPC adapter). The headers are not installed and are
  not included by public headers. Public `tickget()` and `sleepms()` remain in
  `src/core/mrtk_time.c` and delegate to the internal time functions.
- Type definitions that differ (the socket handle type, `socklen_t`,
  `fd_set`) live in a per-OS header that the include path selects, so no
  header needs `#if` to choose them.
- `plat_compat.h`, `plat_time.h`, `plat_net.h`, `plat_serial.h`,
  `plat_stdio.h`, `compat.c`, `time.c`, `net.c`, `serial.c`, `stdio.c`
  and the two `net_types.h` headers are implemented; internal functions use
  the `plat_` prefix. The remaining files in
  the tree are planned; their names are fixed as each service is implemented.

### 4.2 Stubs

A service that a stage has not ported yet has a Windows file whose functions
fail with an explicit unsupported-service message. The executable links, the subcommands that do not use the service work,
and a user who reaches the service gets a clear error instead of a crash or a
silent failure. Serial devices and standard input are implemented on both
backends; neither service has a stub. Terminal detection remains planned.

### 4.3 Build selection

- One CMake variable selects the backend directory (`win32` when `WIN32` is
  true, `posix` otherwise).
- `mrtk_platform` declares an INTERFACE dependency on `ws2_32` on Windows.
  CMake propagates OBJECT-library link dependencies (since 3.12) to consumers,
  including `mrtklib` and the independently linked platform tests.
- `mrtklib` declares its pthread dependency through `Threads::Threads` as a
  PUBLIC link dependency. The CLI and several test targets also retain their
  explicit `pthread` links.
- Features that are absent on a platform are selected by CMake options and
  stub sources, never by `#if`:
  - `MRTK_WITH_RPC` (existing): the RPC adapter or its stub.
  - `MRTK_WITH_CONSOLE` (new): the console feature files or their stub.
    Default ON on POSIX, OFF on Windows (section 5.11).
- The Windows executable embeds an application manifest that selects UTF-8 as
  the active code page (section 5.3).

## 5. Services and contracts

### 5.1 Threads, locks and atomics

Not part of the layer. Shared code keeps using pthreads and C11 atomics; on
Windows winpthreads provides them with the same semantics. The existing aliases
(`rtk_thread_t`, `rtk_lock_t`, `RTK_LOCK_INITIALIZER`, `rtk_lock()`) stay as the
seam for a future MSVC build.

Wrapping the roughly 160 direct pthread calls now would add code with no user
on UCRT64 and no way to test the Windows side. An MSVC build would add a thread
and lock service then; Windows `SRWLOCK` and `CONDITION_VARIABLE` have static
initializers and non-recursive semantics, so they match the current use more
closely than the `CRITICAL_SECTION` that older RTKLIB code used.

### 5.2 Time

- **Tick:** `tickget()` keeps its contract: a millisecond count in a `uint32_t`
  that wraps, so callers compare differences. The POSIX backend keeps the
  current implementation unchanged: `CLOCK_MONOTONIC_RAW` where it exists, and
  `gettimeofday` otherwise or when `clock_gettime` fails. The Windows backend
  uses `QueryPerformanceCounter` (directly or through winpthreads'
  `clock_gettime(CLOCK_MONOTONIC)`, which is implemented with it), so on
  Windows the tick does not jump when the system time is adjusted. Without this
  service the Windows tick would fall back to `gettimeofday`, a wall clock, and
  stream timeouts, reconnect intervals, data rates, time-tagged replay and the
  server cycle would jump with clock adjustments.
- **Sleep:** `sleepms()` keeps its contract ("sleep about this long"). On
  Windows, `Sleep` is limited by the system timer resolution and may also sleep
  shorter than requested for intervals below one tick. RTKLIB's Windows
  applications used `Sleep` with the default resolution. Whether the 10 ms
  server cycle needs a finer timer resolution is measured during stage B.
- The wall-clock functions (`timeget()` and friends) stay in shared code after
  the class 2a fix.

### 5.3 Files and paths

- **Directory creation:** `mkdir` takes one argument on Windows (`compat`).
  `createdir()` treats a drive root (`C:\`) as existing, as the Windows code of
  RTKLIB and MALIB did, and also a UNC root (`\\server\share`), which is new.
- **Path separators:** paths follow the rule of the operating system. On POSIX
  only `/` separates path components; `\` is an ordinary character. On Windows
  both `/` and `\` separate components and may be mixed. A path is split into a
  directory and a file name at its last separator, and a drive root (`C:\`) or
  UNC root (`\\server\share`) is never split. One platform function implements
  this rule, and every site that derives a directory or a file name from a path
  uses it: directory creation, station names from file names, output names of
  `post` and `convert`, tar extraction, and the wildcard expansion of input
  file names (`expath()`).
- **`expath()` on POSIX:** today it splits at the last `/`, or at the last `\`
  when the path has no `/`. It keeps the separator in the directory part and
  lists that directory, so on POSIX a name such as `data\rover*.obs` finds
  nothing (the directory `data\` does not exist), and on Windows
  `C:/data\rover*.obs` is split at the wrong place. With the rule above, POSIX
  results change only for names that contain `\` but no `/`, which then find
  the file the OS means. This is a behaviour change and is made as its own
  change with a test (section 2.3).
- **Joining** keeps using `/`, which Windows accepts; generated paths may
  therefore mix separators (`C:\data/rover.obs`).
- **Drive letters and stream options:** file stream options use a double colon
  (`path::T::+10`), and only serial paths split at a single colon, so
  `C:\data\rover.ubx::T` parses correctly. RTKLIB has used the same grammar on
  Windows for years. A test keeps it that way (section 10).
- **Character encoding:** TOML files and JSON-RPC strings are UTF-8, while the
  narrow Windows file APIs and `argv` use the active code page. The Windows
  executable therefore embeds a manifest with `activeCodePage` set to UTF-8
  (supported since Windows 10 version 1903), which makes the narrow APIs accept
  UTF-8. Converting every file open to wide-character APIs was rejected as far
  more invasive.
- **Positions beyond 2 GiB:** `long` is 32 bits on Windows. Stream files use
  `long` for positions in time-tagged replay and in writing time tags, so logs
  larger than 2 GiB would break. Stage B adds 64-bit seek and tell functions
  and changes those positions to `int64_t`; 64-bit Linux behaviour is
  unchanged. Even then, the default 4-byte time-tag format stores positions in
  32 bits and wraps at 4 GiB; larger logs need the 8-byte format (`::P=8`),
  which exists today. The `post` family reads its input sequentially; its only
  seeks are a short backward step in the HAS reader and offsets inside geoid
  files, so stage A does not depend on 64-bit positions.

### 5.4 Sockets

Only thin primitives are wrapped; the TCP, UDP and NTRIP protocol code (about
1,500 lines) stays shared. The table is the catalog of section 2.2 for
sockets; "documented" rows are backed by the Microsoft documentation named in
section 13. Native Windows platform tests confirm creation and initialization,
close, last error, zero timeouts, the reuse no-op, successful non-blocking
connection, immediate failure and refused-connection completion. Stream-level
direct calls are checked once the library links on Windows in stage B.

| API | Decision | Reason | Basis |
|---|---|---|---|
| `bind`, `listen`, `accept`, `recv`, `send`, `sendto` | direct | Same form; failure is `-1` (`SOCKET_ERROR`), and an invalid socket compares equal to `-1` cast to the platform's handle type (`INVALID_SOCKET`) | to confirm |
| `gethostbyname` | direct | Same form; failure is `NULL` on both; called after a socket has been created, so Winsock is initialized | to confirm |
| `htons`, `htonl`, `ntohl`, `inet_ntoa`, `inet_pton`, `IN6_IS_ADDR_LOOPBACK`, `IN6_IS_ADDR_UNSPECIFIED` | direct | Same form | to confirm |
| `select`, `FD_*` | direct | Every call watches one socket, so Winsock's `FD_SETSIZE` is not a limit; Winsock ignores the first argument | to confirm |
| `setsockopt` with `SO_RCVBUF`, `SO_SNDBUF`, `TCP_NODELAY`, `SO_BROADCAST` | direct | Same form | to confirm |
| `recvfrom` | direct, after a shared-code change | For a datagram longer than the buffer, Linux returns the truncated length while Winsock fills the buffer and fails with `WSAEMSGSIZE`. The UDP read therefore receives into a buffer of the maximum datagram size (65,507 bytes) and copies what fits into the caller's buffer; no datagram is longer than the receive buffer, and the result equals today's Linux behaviour (the excess is dropped) | documented |
| non-blocking connect | platform: `plat_sock_connect_nb` | `fcntl` versus `ioctlsocket`, different error codes; Windows polls completion before calling `connect` again | confirmed on Windows: successful connection, immediate failure and non-blocking receive |
| refused non-blocking connect | platform: `plat_sock_connect_nb` | Winsock reports failed completion through the exception set; poll before another `connect` can start a new attempt | confirmed on Windows: `WSAECONNREFUSED` after about two seconds, with the first and second calls in progress |
| socket creation | platform: `plat_sock_open` | Winsock must be initialized first (below) | confirmed on Windows: first open, also from several threads |
| close | platform: `plat_sock_close` | `close` versus `closesocket` | confirmed on Windows |
| last error | platform: `plat_sock_error` | `errno` versus `WSAGetLastError()` | confirmed on Windows: immediate connect failure; initialization-failure path documented |
| `SO_RCVTIMEO`, `SO_SNDTIMEO` | platform: `plat_sock_disable_timeouts` | `struct timeval` versus a `DWORD` in milliseconds | confirmed on Windows: both read back zero |
| `SO_REUSEADDR` | platform: `plat_sock_reuse_addr` | Different meaning on Windows (another process may bind the same port); the Windows backend does nothing | confirmed on Windows: remains zero |
| `AF_INET`, `AF_INET6`, `SOCK_STREAM`, `SOCK_DGRAM`, `SOL_SOCKET`, `IPPROTO_TCP`, `INADDR_ANY`; `sockaddr`, `sockaddr_in`, `sockaddr_in6`, `in_addr`, `in6_addr`, `hostent`, `socket_t`, `socklen_t`, `fd_set`, `timeval` | direct | Structural names supplied by the selected type header | to confirm |
| handle and address types | per-OS `net_types.h` selected by include path | Types only; invalid handle is `(socket_t)-1`, including Windows `INVALID_SOCKET` | — |

- Starting a non-blocking connection returns "connected", "in progress" or
  "failed" (`PLAT_CONNECT_DONE = 1`, `PLAT_CONNECT_IN_PROGRESS = 0`,
  `PLAT_CONNECT_FAILED = -1`). The same socket is polled on later calls, and
  is left non-blocking. The POSIX backend keeps today's behaviour exactly:
  `fcntl`, repeated `connect`, and zero-timeout `select` on read and write,
  without `SO_ERROR`. A refused attempt may therefore appear done before the
  first receive or send fails.
- The Windows backend first polls write and exception sets with zero-timeout
  `select`: write completes, exception reads `SO_ERROR`, publishes it with
  `WSASetLastError`, and fails. Only when neither is ready does it enable
  `FIONBIO` with `ioctlsocket` and call `connect`, then poll again.
  `WSAEISCONN` completes; `WSAEWOULDBLOCK`, `WSAEALREADY` and `WSAEINVAL` mean
  pending. Other failures preserve their Winsock error. Calling `connect`
  after an attempt has failed starts a new attempt, so calling it before
  checking completion can hide a refusal indefinitely. If failure happens
  between the first poll and the call, it is reported one attempt later.
  Windows retries a refused loopback connection before reporting it: a native
  measurement observed `WSAECONNREFUSED` after 2.06 seconds, and the native
  platform test reports it after 2.0 to 2.1 seconds. Success, immediate
  failure, refusal, initialization (also from several threads), close, error
  retrieval, timeout values and the reuse no-op have passed native platform
  tests.
- The shared `accept_nb()` returns "no pending connection" as the socket value
  0, which is not a safe sentinel for a socket handle. Returning a status and
  the socket separately is a change of shared code; because it also changes
  the edge case of an accepted socket whose value is 0, it is made as its own
  change (section 2.3).

**Winsock initialization.** The socket-creation function initializes Winsock
once after success, using `InitOnceExecuteOnce` without a pthread dependency.
A failed `WSAStartup(MAKEWORD(2, 2), ...)` returns its code through a
thread-local initialization error, read by `plat_sock_error`; the next platform
socket operation clears that override, and a later open retries initialization.
The RPC option checks call `inet_pton` before
any socket exists, and the documentation of `inet_pton` does not say whether
Winsock must be initialized first. This is checked in stage B (section 11); if
it is needed, the same initialization is also exposed on its own and called
before the checks. Putting the initialization into `strinitcom()` was
rejected because the monitor port of `mrtk run` opens a TCP server before the
RTK server starts, which is where `strinitcom()` is called.

**No `WSACleanup`.** Winsock asks for one `WSACleanup` per successful
`WSAStartup`, and `WSACleanup` stops socket operations of all threads in the
process. The current shutdown does not wait for download workers and the
monitor keep-alive thread, so there is no point at which all socket users are
known to have stopped. The process therefore keeps its Winsock reference until
it exits, as RTKLIB and MALIB did. Holding its own reference also means that
CivetWeb's own clean-up cannot break the stream sockets. A matching clean-up
function can be added, without changing callers, once shutdown joins all
workers.

### 5.5 Serial ports

The internal `plat_serial.h` owns an opaque `plat_serial_t`. Shared code keeps
path parsing (`port:brate:bsize:parity:stopb:fctr#tcpport`), the table of 13 accepted
rates (300 through 921600), forwarding to TCP, the error flag and stream state.
The backend owns the device descriptor or handle and any output worker.

- `plat_serial_params_t` carries the parsed path fields under the names of
  the `stropen` documentation, `brate`, `bsize`, upper-case `parity`, `stopb`
  and `fctr` (as a flag), plus `read`, `write` and `buffsize`. Seven bits means
  seven, otherwise eight; O/E selects parity, otherwise none; two stop bits
  means two, otherwise one. Nonzero `fctr` enables RTS/CTS. Neither access
  flag means read only. POSIX ignores `buffsize`; Windows uses at least
  4096 bytes and otherwise the requested size (the stream passes `buffsize`).
- `plat_serial_device_path` prefixes `/dev/` on POSIX and `\\.\` on Windows,
  including COM10 and higher. Both copy at most `size - 6` port characters,
  returning 0 or -1 for a buffer smaller than six bytes. Messages use this path:
  success is the device path; failure is `"%s open error (%d)"`.
- `plat_serial_open` returns 0, `PLAT_SERIAL_UNSUPPORTED_RATE` (-2), or
  `PLAT_SERIAL_FAILED` (-1) with the native error in its output argument
  (`errno` or `GetLastError()`, whose numbers differ). Unsupported rates are
  rejected before opening. POSIX maps available baud constants, with conditional
  high-rate constants confined to its backend. Windows rejects non-positive
  rates; positive rates are left to the driver. Shared code maps unsupported
  rates to `"bitrate error (%d)"`.
- POSIX retains `O_NOCTTY | O_NONBLOCK`, the termios block with ORed `c_cflag`,
  ignored settings return values and `tcflush`. Windows uses exclusive
  `CreateFile` with `OPEN_EXISTING` and `FILE_FLAG_OVERLAPPED`. `GetCommState` /
  `SetCommState` failures also do not fail the open, preserving tolerance of
  devices that reject configuration. Every DCB raw-mode and handshake field is
  set explicitly: binary I/O, selected data/parity/stop bits, RTS/CTS only when
  requested, otherwise asserted RTS; asserted DTR, no DSR or software flow
  control, no null stripping or abort-on-error. Timeouts make reads immediate.
- `plat_serial_read` never waits: bytes (> 0), 0 for no data, negative for a
  failure; interrupted or would-block calls return 0. Windows uses a persistent
  4096-byte read buffer and an independent overlapped request, polling completion
  without waiting. This avoids serialization behind an outstanding write.
- `plat_serial_write` never waits for device I/O in the caller. It returns
  accepted bytes (0 through the request size), negative on failure; interrupted
  or would-block calls accept 0. POSIX writes directly. Windows copies into a
  bounded ring; a Win32 thread sends 4096-byte chunks, sleeping on an event when
  empty and waking on input or close. A device write failure is sticky.
- `plat_serial_close(NULL)` does nothing. Close releases all device resources
  before returning so immediate reopen works. Windows drains until empty or
  10000 ms total, as RTKLIB waits for its writer thread (enough for the largest
  receiver command buffer, 4096 bytes, at 4800 bit/s and above); the limit is
  reached only when flow control holds the output or a large backlog meets a
  slow line. There is no shorter no-progress limit: USB serial drivers complete
  writes per block (about 4 KB with an FTDI converter, over 4 s at 9600 bit/s),
  so no write may complete for seconds while the line is still sending;
  after the drain deadline pending I/O is cancelled and its completion is
  acknowledged, then the worker is joined and all handles and memory released.
  These are drain bounds under flow control, plus cancellation and scheduling:
  Windows does not promise a hard deadline for an unresponsive driver to
  acknowledge cancellation. Storage is never freed with pending I/O or a live
  worker. Native receiver checks must confirm normal drain and reopen behavior.
- `plat_serial_id` supplies the integer used by traces and `strstatx`'s
  `dev = %d`: the POSIX descriptor, or the Windows handle cast to `int`.
  [Microsoft documents 32 significant handle bits](https://learn.microsoft.com/en-us/windows/win32/winprog64/interprocess-communication).

Shared code continues to map read failures to no data and continues to return
0 from `writeserial`, setting its error when fewer than requested bytes are
accepted. Those known defects remain separate changes.

### 5.6 Standard input

`plat_stdio.h` declares `plat_stdin_read(void*, int)` and `plat_stdio_binary()`.
The non-blocking reader has two users: a file stream with an empty path and the
RPC adapter's `watch_stdin` for `--exit-on-stdin-eof`. It returns bytes (> 0), 0
for no data, or -1 for EOF or an error, including invalid standard input.
Would-block and interrupted calls return 0; a non-positive size returns 0.
The file stream maps -1 back to 0, preserving its current never-ending behavior.
The RPC watcher discards bytes, sleeps with `plat_sleepms(100)` on no data,
checks its stop flag each iteration and requests shutdown on -1.

- The layer has one reader at a time and does not coordinate readers. The command
  layer refuses conflicts with `--exit-on-stdin-eof`; refusing two ordinary
  input streams on stdin remains shared-code work. Sequential RINEX/BINEX
  readers use C stdio rather than this primitive.
- POSIX retains the zero-timeout `select` on descriptor 0 followed by `read`.
  Windows uses `GetStdHandle(STD_INPUT_HANDLE)`. The console program does not
  redirect this handle itself; the C runtime keeps it in step with descriptor 0
  (observed with `_dup2` and `_close`), so it also matches C stdio's standard
  input. A missing handle (`NULL` or `INVALID_HANDLE_VALUE`) returns -1.
- Windows classifies the handle with `GetFileType`. Pipes are read only up to
  `PeekNamedPipe`'s available count; zero available bytes means no data and a
  broken pipe means EOF. Disk files use `ReadFile`, with zero bytes meaning EOF.
  A character device with a successful `GetConsoleMode` returns no data without
  consuming console input. Other character devices (including `NUL`) use
  `ReadFile`; unknown types fail. The first implementation supports pipes and
  files, leaving interactive input to the console feature.
- `main` calls `plat_stdio_binary()` before dispatching any subcommand or
  writing help. It does nothing on POSIX. Windows uses `_setmode` on descriptors
  0 and 1 to disable CRLF/control-Z translation for GNSS data and to make
  standard output write LF alone, as on POSIX. Each descriptor is switched only
  when its corresponding process standard handle is present.
- A separate wait primitive or blocked background stdin reader is unnecessary:
  polling preserves the watcher's stop check and joinable shutdown.

### 5.7 Terminal detection

The RPC adapter shows an automatically generated token only when standard
error is an interactive terminal, so that the secret is never written to a
file, pipe or log. On Windows `_isatty` is true for any character device, which
includes printers and serial ports, so the check is a platform function: POSIX
uses `isatty`, Windows reports true only for a console (`GetConsoleMode`
succeeds). A GUI passes the token in `MRTK_RPC_TOKEN`, and `--rpc-no-auth`
(loopback only) skips the check, so neither is affected.

### 5.8 Shutdown requests and crash handling

- The layer installs the handlers and keeps the "shutdown requested" flag;
  applications poll it in their main loop as they poll their own flag today.
  Polling also returns which request arrived, so the existing trace of the
  signal number is kept (on Windows: Ctrl+C or Ctrl+Break). The flag is safe to
  set from a POSIX signal handler and from the Windows console control thread.
- Each application keeps its current POSIX signal set (`mrtk run`: INT, TERM
  and USR2 request shutdown, HUP and PIPE are ignored; `mrtk relay`: INT and
  TERM, HUP and PIPE ignored; `mrtk cssr2rtcm3`: INT and TERM, PIPE ignored).
  Flags that have no meaning on Windows are accepted and ignored.
- On Windows, Ctrl+C and Ctrl+Break request shutdown through
  `SetConsoleCtrlHandler`. The C runtime's `signal(SIGINT, ...)` is documented
  as unsupported for Win32 applications, and `SIGTERM` is never generated.
- Closing the console window (`CTRL_CLOSE_EVENT`) is not handled in the first
  version: the process ends without clean-up. Handling it requires the handler
  to wait until the application reports that clean-up has finished (the system
  allows about five seconds); this can be added without changing the other
  functions, and the stage C port of `relay` is the natural point.
- The crash handler of `mrtk run` (print a message, restore the default action
  and re-raise to obtain a core dump) is a separate platform function. The
  Windows backend does nothing in the first version.

### 5.9 Entropy and environment

The RPC token generator reads 32 bytes of OS entropy (`getrandom` or
`/dev/urandom` on POSIX; on Windows the C runtime's `rand_s`, which uses the
operating system's cryptographically secure generator and needs no extra
library, called eight times for four bytes each). After reading
`MRTK_RPC_TOKEN`, the adapter removes it from the environment (`unsetenv` on
POSIX, `_putenv_s(name, "")` on Windows) so that child processes do not inherit
it.

### 5.10 Process launch

- **Stage A** keeps the existing `execcmd()`, which runs a command line through
  the system shell (the interim exception of section 2.2). The command lines
  that decompress input files are written in a form that `cmd.exe` also accepts
  (double quotes, `<`, `>` and `2>`), so compressed input is expected to work
  when `gzip`, `tar` and `crx2rnx` are on `PATH` (section 11).
- **Stage B** adds a launcher that does not go through a shell: an executable,
  an argument array, additional environment variables, redirection of standard
  streams to files, waiting for the exit status, and terminating a started
  process (so that shutdown can cancel a running download). Values from the
  configuration are passed as separate arguments, so spaces and quotes in them
  are safe. On Windows the arguments are quoted by the C runtime rules into one
  command line and only `.exe` programs are started, because `cmd.exe` parses
  `.bat` and `.cmd` files with different quoting rules. The user's
  `startcmd` / `stopcmd` remain shell commands and get a separate entry point
  (`sh -c`, `cmd /c`) that reports a structured result (exit code, abnormal
  end, could not start). The launcher does not remove the need for the external
  tools themselves (`gzip`, `tar`, `crx2rnx`, `wget`).
- A console-less process (for example one started by a GUI) that calls
  `system()` may open a console window for `cmd.exe`, depending on how the GUI
  created it. This is checked during stage A; if it happens, the launcher (or a
  minimal `CreateProcess` variant of `execcmd()` with `CREATE_NO_WINDOW`, as
  RTKLIB used) moves to stage A.

### 5.11 Interactive console

The local and telnet console of `mrtk run` (the `rtkrcv>` prompt) uses a
terminal device with termios and raw descriptors. It becomes a feature (section
2.1) that is not built on Windows.

- The console code moves out of `apps/rtkrcv/rtkrcv.c` into its own file
  unchanged, next to `vt.c`; `main` reaches it through five entry points
  declared in a small header. A stub file provides the same entry points for
  builds without a console. `MRTK_WITH_CONSOLE` selects one of them, in the same
  way as `MRTK_WITH_RPC`.
- In a build without a console, no console is ever opened, so `--no-console`
  is not required (it is accepted), `--rpc-port` is not required either
  (`mrtk run -s` can run unattended and stop on Ctrl+C), and the requirement of
  `--exit-on-stdin-eof` for `--no-console` counts as met. The console options
  `-p` and `-d` are rejected with an explicit message. Builds with a console
  keep their current rules.

## 6. Public headers and ABI

- The public headers keep using pthread types: `rtksvr_t`, `stream_t`,
  `strsvr_t` and the MADOCA local combination server contain `rtk_thread_t`
  and `rtk_lock_t` members. A program that includes them needs a
  `<pthread.h>` (winpthreads on Windows).
- The layout of these structures depends on the platform's pthread
  implementation, so they are not binary compatible across platforms or
  toolchains. MRTKLIB is a static library used inside its own build tree and
  does not promise a stable ABI.
- `gtime_t` stores seconds in `time_t`, whose width depends on the C runtime
  (64 bits with UCRT64).
- The only other OS header in the public headers, `<sys/select.h>` in the
  umbrella header, is not needed by any public declaration and is removed
  (class 2a). The same change adds the constraints above as a comment next to
  the definition of `rtk_lock_t`, where users of the header see them.
- MSVC would need these types to change (opaque handles, or type headers
  selected per platform); that is left to the time an MSVC build is wanted.

## 7. Checks

### 7.1 What is checked

| Check | What it enforces |
|---|---|
| Conditional macros | Shared code contains no conditional compilation on a macro that the system headers or the compiler of a supported toolchain define. The set of such macros is collected from the toolchains themselves (`-dM -E` over the system headers that the shared code includes, on Linux and on the UCRT64 cross toolchain), plus a short list of platform and compiler names that applies whichever compilers were probed: those of platforms that are not built (`__APPLE__`, `__MACH__`, `_MSC_VER`, `__FreeBSD__`, `__CYGWIN__`) and the main names of the supported ones (`_WIN32`, `_WIN64`, `__MINGW32__`, `__MINGW64__`, `__linux__`, `__unix__`), so that a run with only the host compiler still catches them. Compiler macros used on purpose (`__GNUC__`, `__clang__`, `__cplusplus`) are listed as allowed. Headers of external libraries (CivetWeb, yyjson) are not part of the probe. Checking names alone was rejected: the inventory found OS conditionals (`CLOCK_MONOTONIC_RAW`, `B460800`, `CRTSCTS`) that no list of OS names would contain |
| Public headers | Public headers include no OS header except `<pthread.h>` |
| Direct calls | For sockets, serial devices and standard input, rejects the identifiers of the platform rows of section 5.4 and the serial/standard-input identifiers and system headers listed below. The direct calls themselves are not listed in the script: the catalog of section 5.4 is the single list, and adding a direct call means adding a row there and having it reviewed (section 2.2) |
| Cross build | The MinGW-w64 UCRT64 cross build compiles and links `mrtk.exe` |
| Backend parity | `src/platform/posix/` and `src/platform/win32/` contain the same file names |

The checks cover shared code as defined in section 2.1. Platform backends,
feature files and tests are outside their scope.

### 7.2 Temporary exceptions

The existing OS conditionals in shared code, each removed by the change that
moves its code:

| File | Macros | Removed with |
|---|---|---|
| `apps/rtkrcv/rcvrpc.c` | `__linux__` | entropy service (stage B) |
| `apps/rtkrcv/rcvcmd.c` | `_WIN32` | process launcher (stage B) |
| `src/stream/ntrip_chunk.h` | `_WIN32`, `_WIN64` (maps `strncasecmp` for MSVC) | removed when MinGW is shown not to need it, or kept documented until an MSVC build |

The direct-call check tokenizes shared code with comments and string
and character literals masked, and splices continuations while retaining
physical line numbers. It rejects these platform identifiers:
`socket`, `closesocket`, `ioctlsocket`, `fcntl`, `SO_RCVTIMEO`, `SO_SNDTIMEO`,
`SO_REUSEADDR`, `SO_ERROR`, `WSAStartup`, `WSACleanup`, `WSAGetLastError`,
`WSASetLastError`, `FIONBIO` (use `plat_net.h`); serial identifiers
`termios`, `tcgetattr`, `tcsetattr`, `tcflush`, `cfsetispeed`, `cfsetospeed`,
`O_NOCTTY`, `CRTSCTS` (use `plat_serial.h`); and `STDIN_FILENO` (use
`plat_stdio.h`). `close` and `O_NONBLOCK` also serve files, so are not checked.

It also rejects direct includes of `sys/socket.h`, `netinet/in.h`,
`netinet/tcp.h`, `arpa/inet.h`, `netdb.h`, `winsock2.h`, and `ws2tcpip.h`;
shared code includes `plat_net.h` instead. `sys/select.h` and `sys/time.h`
remain allowed for other socket and time users. `termios.h` is rejected in
shared code, which includes `plat_serial.h` instead.

The check does not enumerate the allowed direct calls. A complete allowlist
would need either a second copy of the catalog plus name lists of every socket
API, kept in step with the catalog, or an analysis of the declarations in the
system headers, which is not reliable because the Windows headers pull in
unrelated services through `windows.h`. A new direct call whose meaning
differs on Windows is therefore caught by review against the catalog and by the
Windows tests, not by this script.

Service exceptions are exact file/token or file/header pairs; unused entries
are errors, independently of conditional exceptions:

| File | Identifiers or headers | Removed with |
|---|---|---|
| `apps/rtkrcv/rtkrcv.c` | `socket`, `SO_REUSEADDR`; `arpa/inet.h`, `netdb.h`, `netinet/in.h`, `netinet/tcp.h`, `sys/socket.h` | console feature files |
| `apps/rtkrcv/vt.c` | `arpa/inet.h`, `netdb.h`, `netinet/in.h`, `netinet/tcp.h`, `sys/socket.h`; `termios.h`, `termios`, `tcgetattr`, `tcsetattr` | console feature files |
| `apps/rtkrcv/vt.h` | `termios.h`, `termios` | console feature files |
| `apps/rtkrcv/rcvrpc.c` | `arpa/inet.h` | RPC port (stage B) |

The stream source has no conditional or direct-call exception left. Serial
headers live in its backend; system feature macros come from the build.
Standard input lives in `stdio.c`. Shared socket types and headers come through
`plat_net.h`. The serial and standard-input checks use the same mechanism as the
socket check, with no allowlist. No additional serial or stdin exceptions are
needed.

### 7.3 Where the checks run

The checks run locally first, together with the test suite, before a change is
merged. Run the platform boundary script from the repository root with the
host compiler, or with both compilers (compiler arguments stay inside the
quoted command):

```sh
python3 scripts/checks/check_platform_rules.py --cc cc
python3 scripts/checks/check_platform_rules.py --cc cc \
  --cc "x86_64-w64-mingw32-gcc -isystem /path/to/winpthreads/include"
```

`--root DIR` selects another source tree; omitting `--cc` defaults to `cc`.
The script collects macros from each compiler's available system headers,
prints violations as `file:line: message`, and exits with status 1 for any
violation or failed macro collection (0 otherwise). It also rejects stale
conditional and service exceptions, enforces the token/include boundaries,
checks public includes against C11 plus `pthread.h`,
and compares backend file names. It is not registered as a ctest test.

Run the checker self-tests with Python's standard library only (no compiler
required):

```sh
python3 scripts/checks/test_check_platform_rules.py
```

The self-tests are also kept outside ctest.
Whether these checks also become CI jobs, and whether a Windows runner is
added, is proposed separately; a Windows runner in particular has a running
cost.

## 8. Known limitations on Windows

- No interactive console; `-p` and `-d` are rejected.
- No automatically generated RPC token when standard error is not a console.
  This includes the MSYS2 mintty terminal, where native programs see a pipe;
  set `MRTK_RPC_TOKEN`, use `--rpc-no-auth` on loopback, or use Windows
  Terminal.
- Closing the console window ends the process without clean-up (for example
  without saving the navigation data file).
- Decompressing input needs `gzip`, `tar` and `crx2rnx` on `PATH`, and downloads
  need `wget`, in every stage. Until the stage B launcher, paths with characters
  that `cmd.exe` treats specially (`%`, `^`, `&`) may also fail.
- Generated paths may mix `/` and `\`.
- Windows 10 version 1903 or later (UTF-8 active code page).
- Until stage B, time-tagged stream files larger than 2 GiB are not supported;
  after it, the default 4-byte time tags still wrap at 4 GiB (use `::P=8`).
- Sleep intervals follow the system timer resolution.
- Data still unsent when a socket is closed at process exit may be lost
  (sockets are closed without `shutdown()`).
- Closing a serial port may drop the last bytes written just before it with
  some USB serial converters: with an FTDI FT232R, the bytes still in the
  converter (about 130 of 4096 at 9600 bit/s) did not arrive after the write had
  completed. RTKLIB's Windows close has the same order (writes complete, then
  the handle is closed). Whether other converters behave alike is not yet
  measured.
- Public structures contain pthread types; MSVC is not supported.

## 9. Stages

| Stage | Content | Build | Supported on Windows |
|---|---|---|---|
| A | Class 2a fixes; layer skeleton with stubs; `compat`, time and path services; socket primitives, serial devices and standard input in both backends; UTF-8 manifest; the checks of section 7; POSIX-only tests built only on POSIX (section 10) | `MRTK_WITH_RPC=OFF`, `MRTK_WITH_CONSOLE=OFF` | `post`, `convert`, `ssr2osr`, `ssr2obs`, `bias`, `dump`, `l6extract` |
| B | Socket follow-ups listed below, terminal detection, shutdown requests (including Ctrl+C), entropy and environment, the process launcher, 64-bit file positions; tests that drive `mrtk run` through RPC | RPC on | `mrtk run` driven by RPC |
| C | Console close handling with clean-up; remaining relay needs | RPC on | `relay`, `cssr2rtcm3` |

Sockets, serial devices and standard input are implemented on both backends
in stage A; none uses a stub. Ctrl+C remains with shutdown requests in stage B.
Stage B retains the maximum-size UDP read buffer, changing
`accept_nb()`'s "0 = no connection" sentinel as its own change, checking
`inet_pton` before Winsock initialization in RPC, running the stream-level
socket tests once the library links on Windows, and fixing the `%d` trace
format for 64-bit socket handles.

In stage A, `run`, `relay` and `cssr2rtcm3` are linked but documented as
unsupported; there is no special refusal at dispatch time. A service that is
not ported yet fails with its stub's message, and anything that only uses files
works.

## 10. Testing

- **Before code moves (on Linux):** characterization tests for the serial
  backend (a pseudo-terminal opened as `pts/N:115200:8:n:1`), TCP client,
  server and UDP over loopback, the standard input EOF watcher, signal-driven
  shutdown, and a file stream whose path contains a single colon
  (`.../C:/x.ubx`) with `::` options. Serial coverage includes access modes,
  exact status text, descriptor closure and device loss; stdin includes an
  invalid descriptor and its preserved stream state.
- **Platform tests:** tests of the platform functions follow the backend
  layout. Tests of a contract that is the same on both systems (the tick never
  goes backwards, end of file on a pipe returns -1, loopback sockets, a serial
  open that fails) live in `tests/platform/` and run on both. Tests whose
  expected results differ (`a\b.obs` is one name on POSIX and a directory plus
  a file name on Windows; drive and UNC roots; a console versus `NUL`; serial
  device names) or that only mean something on Windows (non-ASCII paths through
  the UTF-8 manifest) live in
  `tests/platform/posix/` or `tests/platform/win32/`. The same CMake variable
  that selects the backend selects the directory, so these tests need no
  conditional compilation either.
- **Other tests that are POSIX-only:** three existing tests check shared code
  but use POSIX facilities in their test harness: `utest_geoid_threads` (a
  temporary directory with `mkdtemp`), `utest_trace_sink` (a temporary
  directory, and changing `PATH` with `setenv` / `unsetenv`) and
  `utest_rcvcmd_events` (POSIX wait statuses of the start and stop commands,
  `kill -9 $$`, a temporary directory, `chdir`). They stay where they are,
  because `tests/platform/` is for tests of the platform functions, and a CMake
  list marks them POSIX-only, so they are built and registered only on POSIX.
  Their harnesses become portable once the platform pieces exist: in stage A a
  small test helper for temporary directories and environment changes (with
  POSIX and Windows files, selected like the backends) lets the geoid lock and
  trace sink tests run on Windows, which also exercises winpthreads early; the
  command-event test follows the stage B process launcher, which replaces the
  interim decoding of wait statuses that the test checks today.
- **Socket platform tests (stage A):** TCP/UDP open and close without prior
  initialization; simultaneous first opens from several threads; non-blocking
  loopback connection with repeated polling and an empty receive; immediate
  address-family failure. Per-OS tests read timeouts (`timeval` or `DWORD`),
  check reuse enabled on POSIX and unchanged on Windows, and connect to a
  closed ephemeral loopback port. POSIX pins the existing failed-or-done result;
  Windows requires `WSAECONNREFUSED` within ten seconds and prints elapsed
  time and whether the first and second calls stayed pending. POSIX fills a
  loopback accept queue to require a second pending result, skipping only
  when `tcp_abort_on_overflow` is enabled. No deterministic Windows pending
  fixture is asserted separately. Every port is assigned by binding port zero.
  Tests link only the platform objects (plus the thread test's pthread
  dependency), have `utest;platform` labels and bounded ctest timeouts.
- **Serial and standard-input platform tests (stage A):** pipe data, an empty
  open pipe, buffered data followed by EOF, an invalid descriptor, non-positive
  size, disk EOF and C stdio binary input/output run on both backends. The
  binary case checks CRLF, control-Z and LF-only output. Shared serial tests
  check missing-device errors and NULL close. POSIX tests use a pseudo-terminal
  for immediate reads, bidirectional I/O, close/reopen, path truncation and
  unsupported rates without descriptor leakage. Windows tests check its device
  namespace, truncation, non-positive rates, ERROR_FILE_NOT_FOUND and NUL EOF.
  CMake selects the per-OS helper and tests through `MRTK_PLATFORM`; each case
  has `utest;platform` labels, a 10 s timeout and links only `mrtk_platform`.
- **On Windows, stage A:** a native MSYS2 UCRT64 build runs the C unit tests and
  the `post`-family regression tests, selected by label
  (`ctest -LE "realtime|console|rpc"`). The existing bash and Python tests are
  expected to run in the MSYS2 environment without changes (section 11);
  rewriting them is considered only if they become CI jobs.
- **On Windows, stage B:** the loopback socket tests also run on Windows,
  including a failed non-blocking connection and a UDP datagram longer than the
  read buffer. Real-time tests drive `mrtk run` through RPC instead of the
  telnet console that today's harness uses (`-p`); the console tests stay
  POSIX-only; the RPC tests take into account that a build without a console
  accepts option combinations that a build with a console refuses.
- **Positions beyond 2 GiB and 4 GiB (stage B):** replay is tested with a
  sparse file (a few records at the end of a file whose nominal size exceeds
  4 GiB, addressed by 8-byte time tags), and the conversion of a position into
  a 4-byte or 8-byte tag is tested as a small function. Both need little disk
  space and time. On NTFS a file is sparse only after it is marked so
  (`FSCTL_SET_SPARSE`), which a Windows test helper does; a file of nominal
  size 5 GiB then occupies 64 KiB on NTFS and 4 KiB on ext4, while an
  unmarked NTFS file allocates the whole gap. A full-size test that writes
  more than 4 GiB through a stream is not kept in the repository; it is run
  once locally at the end of stage B. Because `long` is 64 bits on Linux, a
  regression to 32-bit positions shows only when the tests run on Windows;
  they run there at the end of each stage and for changes to the stream
  code.
- **Serial on Windows (stage A):** run the independently linked `serial_check`
  with a receiver. It is built on both systems and is not a ctest. Usage:
  `serial_check <port> <baud> [<seconds> [<hex bytes to send> [<hex prefix to expect>]]]`.
  It prints the path/open result, reads and samples bytes, optionally sends a
  command and looks for a reply prefix, closes and immediately reopens, reads
  again, then queues up to 32768 zero bytes and times close. This confirms
  read/write progress, command replies, immediate reuse and bounded draining
  with the actual device/driver. Zero-byte flooding is a manual operation;
  use a device whose protocol tolerates it. A USB virtual serial port (the
  "USB" port of many receivers) communicates whatever bit rate, parity or
  stop bits are set, so it shows only that open, read, write and reopen work
  with its driver. Whether the settings take effect, and draining at a slow
  rate, need a real UART (for example a receiver's UART behind a USB-serial
  converter): the receiver answers at the right rate and not at a wrong one.
- **Serial loopback (later):** a USB-serial converter with TX and RX
  connected (and RTS and CTS for flow control) allows an opt-in Windows test
  that runs only when an environment variable names the port: written bytes
  are read back, the elapsed time shows the bit rate in effect, and close
  drains and reopens at a slow rate. One UART sends and receives with the
  same settings, so a parity or stop-bit mismatch does not show; converters
  of several chip vendors show driver differences. Two converters connected
  to each other (TX to RX, RTS to CTS, ground) also show setting mismatches,
  both directions at once, and the flow-control stall: when one side stops
  reading, its RTS holds the other side's output, and that side's close must
  return after the drain limit.
- **Encoding:** opening a file whose path contains non-ASCII characters, given
  in a TOML file and through RPC.

## 11. Items to confirm during implementation

Outstanding statements are expected but not yet confirmed on Windows; completed
checks are marked explicitly below. The design is
re-checked against this list at the end of stage A and at the end of stage B:
each item gets a verdict (confirmed, or changed with the change described). A
decision is reopened only when a build or a test shows that it cannot work;
other findings go to future work.

| Stage | Item |
|---|---|
| A | The UTF-8 manifest makes the UCRT file functions and `argv` accept UTF-8 paths |
| A | `system()` in a `mrtk` started by a GUI does not open a console window (otherwise the launcher moves to stage A) |
| A | Compressed input decompresses through `cmd.exe` when the tools are on `PATH` |
| A | Paths with `\`, drive roots and UNC roots in `post` and `convert` |
| A | The bash and Python tests run unchanged under MSYS2 |
| A | The time service: monotonic tick on Windows |
| B | The "to confirm" rows of the socket table (section 5.4), including `inet_pton` before Winsock initialization |
| A | Socket creation with Winsock initialization (including simultaneous first opens), close, last error, zero timeouts and reuse doing nothing: confirmed by native platform tests |
| A | Successful non-blocking connect and immediately failing connect: confirmed by native platform tests |
| A | Failed non-blocking connections are reported through the exception set: confirmed by the native platform test (refusal reported after 2.0 to 2.1 s) |
| A | Serial read/write without blocking, settings and reopening after close: confirmed with a receiver on its UART behind an FTDI converter (NMEA at the set rate, garbage at others, a command answered) and on its USB virtual serial port |
| A | Drain at close: confirmed with two connected FTDI converters at 9600 bit/s (the drain runs until empty or 10 s; the converter drops about 130 bytes still in it at close, section 8) |
| A | EOF on a pipe as standard input when the parent exits: confirmed by native platform tests |
| A | LF-only lines on a console after binary mode: to confirm in a console window |
| B | Ctrl+C: to confirm with the shutdown request service |
| B | Terminal detection for a console, `NUL`, a pipe and mintty |
| B | winpthreads behaviour under the server (condition waits, static initializers) |
| B | The 10 ms server cycle with the default timer resolution |
| B | The launcher's quoting, `.exe` restriction and termination |
| B | Positions beyond 2 GiB and 4 GiB in time-tagged files (sparse-file tests on both systems, one full-size write) |

## 12. Future work

- Clean-up on console window close (stage C).
- A thread and lock service, and changed public types, for MSVC.
- A matching `WSACleanup` once shutdown joins all workers.
- Treating MSYS2 mintty as a terminal (it is detectable only through an
  undocumented pipe naming convention).
- Aligning the POSIX signal sets of the applications (a POSIX behaviour
  change).
- Refusing two input streams on standard input (shared code).
- Using the 64-bit seek and tell functions at every seek in shared code
  (also the HAS reader and the geoid files, whose offsets fit in 32 bits
  today) and forbidding `fseek` / `ftell` there, so that a regression to
  32-bit positions is caught on every platform.
- Replacing the external `gzip` / `wget` tools with libraries or shipping them.
- A finer timer resolution for the server cycle, if stage B measurements show a
  need.

## 13. References

- MinGW-w64 v14.0.0: winpthreads `pthread.h`, `pthread_time.h`, `thread.c`,
  `clock.c`, `COPYING`.
- Microsoft documentation: `select` (non-blocking connect results);
  `recvfrom` (`WSAEMSGSIZE`); C runtime `rand_s`; `WSAStartup` and `WSACleanup` (reference
  counting, effect on other threads); `inet_pton` (error codes);
  `SetConsoleCtrlHandler` and `HandlerRoutine` (handler thread, timeouts);
  C runtime `signal` (`SIGINT`, `SIGTERM` on Windows) and `_isatty` (character
  devices); `Sleep` (timer resolution); "Acquiring high-resolution time
  stamps"; "Use UTF-8 code pages in Windows apps"; `SOL_SOCKET` socket options
  (timeout type).
- RTKLIB v2.4.3 b34 and MALIB 1.2.0: Win32 code in `src/stream.c`,
  `src/rtkcmn.c`, `src/rtksvr.c`, and the console application build files.
- Serial and standard-input implementation references:
  [CreateFile](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-createfilea)
  (device namespace, exclusive opens, overlapping reads and writes),
  [DCB](https://learn.microsoft.com/en-us/windows/win32/api/winbase/ns-winbase-dcb)
  (raw mode and modem lines),
  [COMMTIMEOUTS](https://learn.microsoft.com/en-us/windows/win32/api/winbase/ns-winbase-commtimeouts)
  (immediate reads and finite writes),
  [PurgeComm](https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-purgecomm),
  [CancelIoEx](https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-cancelioex)
  and [GetOverlappedResult](https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-getoverlappedresult)
  (cancellation acknowledgement and storage lifetime),
  [GetStdHandle](https://learn.microsoft.com/en-us/windows/console/getstdhandle),
  [_setmode](https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/setmode),
  [GetFileType](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-getfiletype),
  [PeekNamedPipe](https://learn.microsoft.com/en-us/windows/win32/api/namedpipeapi/nf-namedpipeapi-peeknamedpipe)
  and [GetConsoleMode](https://learn.microsoft.com/en-us/windows/console/getconsolemode).
  POSIX counterparts:
  [open](https://pubs.opengroup.org/onlinepubs/9799919799/functions/open.html),
  [read](https://pubs.opengroup.org/onlinepubs/9799919799/functions/read.html) and
  [termios](https://pubs.opengroup.org/onlinepubs/9799919799/basedefs/termios.h.html).
