# QuickJS

Core source subset from [QuickJS 2026-06-04](https://bellard.org/quickjs/quickjs-2026-06-04.tar.xz).
Upstream archive SHA-256: `b376e839b322978313d929fd20663b11ba58b75df5a46c126dd19ea2fa70ad2a`.
See LICENSE. The embedded target does not include the upstream CLI or standard modules with filesystem access.

Local change: the CONFIG_ATOMICS definition accepts an opt-out, used for the
single-threaded Win32 prototype to avoid the POSIX thread dependency. Do not
assume production Worker/Atomics support.
