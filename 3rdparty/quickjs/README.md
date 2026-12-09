# QuickJS

Core source subset from [QuickJS 2026-06-04](https://bellard.org/quickjs/quickjs-2026-06-04.tar.xz).
Upstream archive SHA-256: `b376e839b322978313d929fd20663b11ba58b75df5a46c126dd19ea2fa70ad2a`.
See LICENSE. The embedded target does not include the upstream CLI or standard modules with filesystem access.

Local changes: the CONFIG_ATOMICS definition accepts an opt-out, used for the
single-threaded Win32 prototype to avoid the POSIX thread dependency. Do not
assume production Worker/Atomics support.

For MSVC, the same core is built as C11: the bytecode interpreter uses its existing
switch dispatch, integer bit scans use MSVC intrinsics, and the wall clock uses
Win32 system time converted from FILETIME to Unix microseconds. The GNU build
does not need Visual Studio and continues to use its existing computed dispatch.
The C++ bridge and C engine share the same JSValue layout and limb width.
Conversions between value types copy the representation without touching
reference counts; only the optional pointer-based CHECK_JSVALUE diagnostics
need an explicit pointer conversion.
