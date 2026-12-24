# Content Provider Integration Guide (Contributor Boundary)

This document defines the clean, provider-independent integration contract for implementing a replacement content marketplace or discovery provider in **Endstone Manager** as a future contribution.

> **Important:** Stage 8 removed all legacy Marketplace, LeviCatalogue, and CurseForge implementations without building a replacement. Endstone Manager ships **zero built-in marketplace providers** and remains 100% functional without any provider registered.

---

## A. Repository Requirements
- **Language & UI:** Native **C++20** and **Qt 6 Widgets** (`Qt 6.12.1` release target). No Electron, QML, Node.js, Python GUI, or webview replacements.
- **Build System:** **CMake** (`CMakeLists.txt`). Follow existing `src/` directory layout and warning discipline (`/W4 /utf-8` on MSVC; `-Wall -Wextra -Wpedantic` on GCC/Clang).
- **Platforms:** Windows x64 and Linux x86-64.
- **Local Build & Test:**
  ```powershell
  powershell -ExecutionPolicy Bypass -File scripts/validate-local.ps1
  ```

---

## B. Integration Architecture
- **Boundary Header:** [ContentProviderBoundary.hpp](../../src/content/ContentProviderBoundary.hpp) (`namespace content::provider`)
  - `ProviderCapability` flags: `Search`, `Categories`, `Versions`, `DirectDownload`, `IntegrityHash`, `RequiresAuth`.
  - Value types: `ProviderMetadata`, `ContentQuery`, `ContentDescriptor`, `DownloadDescriptor`, `ProviderError`, `SearchOutcome`, `DownloadOutcome`.
  - Abstract contract: `IContentProvider` (`metadata()`, `search(...)`, `resolveDownload(...)`, `cancel()`).
  - Registry: `ContentProviderRegistry::instance()` — starts empty; supports `registerProvider(...)`, `unregisterProvider(...)`, `find(...)`, and `providers()`.
- **Shared Networking:** Reuse `net::HttpRequest`, `net::HttpResponse`, `net::AsyncHttpTransport`, and `net::redactCredentials(...)` in [HttpTransport.hpp](../../src/services/HttpTransport.hpp). Do not reintroduce provider-specific global HTTP stacks or duplicate credential redaction.
- **Local Install & Provenance Handoff:**
  - Every downloaded package **must** be handed off to existing local inspection and transactional installation workflows:
    - `content::inspectPacks(...)` / `content::installPacks(...)` ([BedrockPacks.hpp](../../src/content/BedrockPacks.hpp))
    - `content::inspectPlugin(...)` / `content::installPlugin(...)` ([Plugins.hpp](../../src/content/Plugins.hpp))
    - `content::recordProvenanceReceipt(...)` ([ContentProvenance.hpp](../../src/content/ContentProvenance.hpp))
  - Do **not** write directly into `behavior_packs/`, `resource_packs/`, `plugins/`, or `worlds/` bypassing transactional backup/rollback.
- **Compatibility Validation:**
  - Pass installed or staged content through the Stage 7 Compatibility Intelligence Engine ([CompatibilityEngine.hpp](../../src/content/CompatibilityEngine.hpp), e.g., `scanArchiveFile(...)` and `scanServerBlocking(...)`).
  - Do **not** create a second, conflicting compatibility classifier.
- **Files Not to Modify Unnecessarily:** `MainWindow` shell chrome, `AnimationEngine`, `MotionController`, `TypographyManager`, `NotificationService` internals, `SoundManager`, `CompatibilityEngine` rules, and `ServerProcess` lifecycle.

---

## C. Threading & Performance
- All network calls, pagination, thumbnail fetches, and JSON parsing **must** be asynchronous and non-blocking on the GUI thread.
- `search(...)` and `resolveDownload(...)` **must** honor `cancel()` and safely discard stale completions (e.g., via generation counters or `QPointer`).
- Enforce bounded response sizes, request timeouts, pagination limits, and rate-limit backoff.
- Cache metadata responsibly and operate gracefully when offline (`ProviderErrorCode::Offline`).

---

## D. Security Requirements
- **HTTPS / TLS only** for remote endpoints and downloads; validate URLs and redirect hosts strictly.
- **Untrusted Archives:** Reuse `content::PackageArchive` and `content::compat::scanArchiveFile(...)` limits (path traversal, absolute paths, drive letters, zip bombs, entry count, uncompressed size, directory depth).
- **No Arbitrary Execution:** Never execute downloaded scripts, binaries, or plugins automatically.
- **Explicit User Approval:** Require explicit user confirmation before installing content or modifying world pack activation.
- **Credentials & Logging:** Never log API keys, bearer tokens, entity tokens, or cookies. Pass error text through `net::redactCredentials(...)`. Store any required personal API keys safely and opt-in only.
- **Integrity vs Trust:** Document honestly that matching a SHA-256 checksum verifies download integrity against the declared hash only — it does **not** prove the package author or content is trustworthy.

---

## E. Licensing & Provenance Rules
- **License:** Endstone Manager is licensed under **Apache-2.0**.
- **Strict No-GPL Copying:** Do **not** copy source code, assets, icons, stylesheets, or bundled catalogue databases from GPL-licensed server managers or third-party repositories. Public availability on GitHub is **not** permission to copy.
- **Originality & Review:** Contributors must provide original implementations or appropriately licensed dependencies/assets with documented provenance, SPDX license identifiers, and copyright notices.
- **PR Review Checklist:** License compliance, dependency licenses, asset provenance, security boundaries, architecture reuse, automated tests, and Windows + Linux CI builds.

---

## F. Minimum Testing Contract
Every future provider contribution must include automated tests covering:
1. Provider registration, lookup, and unregistration via `ContentProviderRegistry`.
2. Request/response model parsing and malformed JSON handling.
3. Offline, timeout, HTTP error, rate-limit, and authentication-required paths.
4. Prompt cancellation and stale-response rejection.
5. Security boundaries (non-HTTPS rejection, redirect validation, credential redaction, traversal/zip-bomb archive rejection).
6. Download integrity check (valid hash vs mismatch).
7. Transactional local install handoff + `ProvenanceReceipt` recording.
8. `CompatibilityEngine` static scan integration without duplicating validation logic.
9. Both Windows x64 and Linux x86-64 builds and full CTest suite passing.
