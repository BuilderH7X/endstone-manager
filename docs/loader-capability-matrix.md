# Authoritative Loader Capability Matrix

Implemented in [`src/services/LoaderCapabilities.hpp`](../src/services/LoaderCapabilities.hpp) and [`LoaderCapabilities.cpp`](../src/services/LoaderCapabilities.cpp). Manager UI controls, companion installers, and backup workflows query this matrix instead of assuming uniform capabilities across loaders and operating systems.

## 1. Platform & Loader Matrix

| Loader | Platform | Support Tier | Companion IPC | Lip Package Execution | Live Database Backup | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| **Endstone** | Windows x64 | Supported (Native) | Named Pipe + HMAC-SHA-256 (`Protocol v1/v2`) | No | Supported (Hold/Resume flush) | Verified Endstone `0.11.17` (`BDS 1.26.70.3`). |
| **Endstone** | Linux x86-64 | Supported (Native) | `AF_UNIX` + `SO_PEERCRED` + HMAC (`Protocol v1/v2`) | No | Supported (Hold/Resume flush) | Verified Ubuntu 24.04 (`Clang 18.1.3` + `libc++`). |
| **LeviLamina** | Windows x64 | Supported (Native) | Named Pipe Transport (`levilamina-companion`, SDK-gated) | Reviewed Dry-Run + Apply | **Disabled** (Unsafe until Phase 9 proof) | Verified `26.60.14` (`BDS 1.26.60.6`). |
| **LeviLamina** | Linux x86-64 | **Unsupported Native** | Disabled | Disabled | Disabled | Wine/Proton marked `ExperimentalExternalEmulation` and disabled by default. |
| **Vanilla BDS** | Windows & Linux | Supported | No loader plugin API | No | Offline backup only | Official clean BDS runtime. |
| **Custom Server** | Windows & Linux | Supported (Process) | None unless compatible | No | Offline backup only | Arbitrary user-supplied server executable. |

## 2. Explicit Policy Enforcements

- Unmodified third-party LeviLamina `.dll` binaries remain **strictly rejected** for Endstone servers (`Phase 8` research).
- `LeviStone` (`v0.11.15-post.1`) supports Python Endstone plugins inside LeviLamina only; native C++ Endstone binaries are explicitly excluded.
- LeviLamina live database backups stay disabled until upstream DB hold/flush semantics are proven safe in Phase 9.
