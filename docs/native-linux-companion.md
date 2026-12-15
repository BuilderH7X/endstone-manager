# Native Linux Endstone Companion Architecture

## 1. Overview

Phase 7 promotes the Endstone companion from Windows-only Named Pipes to a cross-platform native IPC architecture supporting Linux x86-64 (`Ubuntu 24.04` / modern systemd/POSIX distributions).

## 2. Transport & Security Design

- **Socket Path**: `$TMPDIR/endstone-manager-<64-hex-endpoint>` when `TMPDIR` starts with `/` and stays under 32 bytes; otherwise `/tmp/endstone-manager-<64-hex-endpoint>` (`sizeof(sockaddr_un::sun_path)` checked explicitly before bind).
- **Socket Mode & Peer Authentication**:
  - Bound socket permissions are set immediately via `::chmod(..., 0600)`.
  - Accepted connections verify kernel credentials via `::getsockopt(..., SOL_SOCKET, SO_PEERCRED, ...)` and require `cred.uid == ::geteuid()`.
- **Cryptographic Framing ([`shared/companion/Sha256.hpp`](../shared/companion/Sha256.hpp))**:
  - Pure C++20 SHA-256 and RFC 2104 HMAC-SHA-256 implementation shared between Windows and Linux.
  - Ephemeral challenge nonces read from `/dev/urandom` on Linux (`BCryptGenRandom` on Windows).
  - Constant-time HMAC proof comparison (`equalProof()`).
- **Protocol Negotiation ([`shared/companion/Frame.hpp`](../shared/companion/Frame.hpp), [`endstone-plugin/src/Pipe.cpp`](../endstone-plugin/src/Pipe.cpp))**:
  - Protocol v1 and v2 negotiation (`isSupportedProtocol()`), with v2 transcripts binding `loader`, `loaderVersion`, `bdsVersion`, and `companionVersion` (`"1.2.0"`).
  - Replaced `std::jthread` / `std::stop_token` with portable `std::thread` + `std::atomic_bool` (`stop_`), ensuring clean compilation under both Windows `clang-cl` and Linux Clang `18.1.3` + `libc++`.

## 3. Manager & Installer Support

- [`CompanionConnection.cpp`](../src/ipc/CompanionConnection.cpp) connects over Qt `QLocalSocket` on both Windows Named Pipes and Linux Unix domain sockets, verifying server identity, session tokens, and Protocol v1/v2 challenge-response proofs.
- [`CompanionInstaller.cpp`](../src/services/CompanionInstaller.cpp) validates Linux binaries as **ELF64 x86-64** shared libraries (`endstone_manager_bridge.so`), verifies SHA-256 checksums (`SHA256SUMS`), and checks embedded Endstone `0.11.17` / Bedrock `26.70` compatibility markers before staging into a server's `plugins/` directory.

## 4. Build & Verification (`endstone-manager-bridge-linux-x86_64`)

- Built cleanly on Ubuntu 24.04 (`Clang 18.1.3` + `libc++`, `-stdlib=libc++`) in GitHub Actions runs [`49457091104`](https://github.com/BuilderH7X/endstone-manager/actions/runs/49457091104) and [`49457093351`](https://github.com/BuilderH7X/endstone-manager/actions/runs/49457093351).
- `AF_UNIX` handshake and frame-fragmentation test (`companion-pipe` / `BridgePipeTest`) passed in **`0.12 s`**.
- Linux x86-64 companion artifact uploaded with checksum:
  - `cf52a7bdb6a931318ebd6606d7cb6209240cf56e3b28ccdbde41edca2cc7dcc1  endstone_manager_bridge.so`
